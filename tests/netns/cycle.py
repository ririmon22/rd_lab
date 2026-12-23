#!/usr/bin/env python3
"""端末 A の接続・切断（または再接続）を繰り返し、試行ごとの時刻と成否を CSV に残す。

  cycle.py --count N --out FILE [--op connect|reconnect] [--both] [--retries 1] [--gap 10]
           [--before CMD] [--after CMD]

1 試行: (--before) → メニュー 1（reconnect なら 4）→ sa-ready と最初の MACsec ping の応答を待つ →
        (--after) → メニュー 3 で切断（reconnect では切断せず次の試行へ）→ --gap 秒待つ
--both     端末 B も起動し、A と同時に接続・切断する。なければ B は手動で接続しておく
--retries  1 試行の中で、失敗したときに接続し直す回数の上限（1 = やり直さない）
--before / --after  試行ごとに実行するシェルコマンド。環境変数 TRIAL に試行番号が入る

rd-supplicant を子プロセスとして起動し、人と同じメニュー番号を標準入力に書く。時刻は
rd-supplicant の事象ログと ping -D の値（どれも同じホストの UTC）。列の意味は手順書の付録を参照。
手動で動かしている端末 A（--both なら B も）の rd-supplicant は、先に終了しておく。root で動かす。
"""
import argparse
import csv
import datetime
import os
import re
import subprocess
import threading
import time

ROOT = os.environ.get("RD_LAB_ROOT")
BIN = os.path.join(ROOT, "rd-supplicant/bin/rd-supplicant") if ROOT else "/opt/rd-supplicant/bin/rd-supplicant"
CONF = os.path.join(ROOT, "config") if ROOT else "/etc/rd_lab"
SUPPLICANT = {
    "a": ("rd-a", BIN, os.path.join(CONF, "terminal-a.conf")),
    "b": ("rd-b", BIN, os.path.join(CONF, "terminal-b.conf")),
}
PEER = "198.18.30.12"
# 列名: 端末 A のログの行に現れる文字列。試行を始めてから最初の 1 行の時刻を取る。
EVENTS = {
    "E00": "段階=接続 ", "E05": "段階=EAP-TLS 対象=A", "E06": "段階=MKA 対象=A",
    "E09": "結果=送受信SA有効", "READY": "-> sa-ready",
}
EVENT_RESULT = {"E05": "結果=成功", "E06": "結果=開始 "}
# MACsec IF にアドレスが付いてから ping を始める（IF の出現を 10 ms ごとに確かめる）。
PROBE = ("until ip -4 -o addr show dev macsec0 2>/dev/null | grep -q inet; do sleep 0.01; done; "
         f"while :; do ping -D -n -i 0.02 -I macsec0 {PEER} 2>/dev/null; sleep 0.02; done")
FIELDS = ["trial", "attempt", "op", "result", "reason", "T_OP", *EVENTS, "E12", "T_DISC", "DISC_DONE",
          "S_AUTH_ms", "S_KAY_ms", "S_MKA_ms", "S_FIRST_ms", "S_TOTAL_ms", "D_TERM_ms"]


class Terminal:
    """メニューを標準入力で操作する rd-supplicant 1 つ。出力の行を時刻付きでためる。"""

    def __init__(self, side):
        namespace, binary, config = SUPPLICANT[side]
        self.process = subprocess.Popen(["ip", "netns", "exec", namespace, binary, config],
                                        stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                        stderr=subprocess.STDOUT, text=True)
        self.lines = []
        threading.Thread(target=self._read, daemon=True).start()
        if not self.wait("embedded wpa_supplicant", 0, 10):
            raise SystemExit(f"端末 {side} が起動しない: {self.lines}")

    def _read(self):
        for line in self.process.stdout:
            self.lines.append(line.rstrip())

    def choose(self, number):
        """メニュー番号を入力し、(それより前の行数, 時刻) を返す。"""
        mark = len(self.lines)
        self.process.stdin.write(f"{number}\n")
        self.process.stdin.flush()
        return mark, time.time()

    def find(self, text, mark, also=""):
        """mark 行目以降で text（と also）を含む最初の行の時刻を返す。なければ None。"""
        for line in self.lines[mark:]:
            if text in line and also in line:
                stamp = re.search(r"\d{4}-\d\d-\d\dT[\d:.]+", line)
                if stamp:
                    moment = datetime.datetime.fromisoformat(stamp.group())
                    return moment.replace(tzinfo=datetime.timezone.utc).timestamp()
        return None

    def wait(self, text, mark, seconds):
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            if (when := self.find(text, mark)) is not None:
                return when
            time.sleep(0.01)
        return None


def first_reply(probe, seconds, skip_before):
    """ping -D の出力から、skip_before 以降の最初の応答の受信時刻を返す。"""
    result = []

    def read():
        for line in probe.stdout:
            match = re.match(r"\[(\d+\.\d+)\] \d+ bytes from", line)
            if match and float(match.group(1)) >= skip_before and not result:
                result.append(float(match.group(1)))

    thread = threading.Thread(target=read, daemon=True)
    thread.start()
    end = time.monotonic() + seconds
    while not result and time.monotonic() < end:
        time.sleep(0.01)
    return result[0] if result else None


def attempt(terminal_a, terminal_b, op):
    """1 回の接続を行い、CSV の 1 行分の辞書を返す。"""
    if terminal_b:
        terminal_b.choose(1)
    mark, started = terminal_a.choose(4 if op == "reconnect" else 1)
    row = {"op": op, "T_OP": started, "result": "失敗", "reason": ""}
    # 再接続では、古い MACsec IF が消えてから probe を始める。
    if op == "reconnect":
        terminal_a.wait("disconnect complete", mark, 10)
    probe = subprocess.Popen(["ip", "netns", "exec", "rd-a", "setsid", "sh", "-c", PROBE],
                             stdout=subprocess.PIPE, text=True)
    try:
        end = time.monotonic() + 95            # 認証の期限 30 秒 + SA の上限 60 秒 + 余裕
        while time.monotonic() < end and not terminal_a.find("-> sa-ready", mark):
            if terminal_a.find("-> disconnected", mark) and \
                    terminal_a.find("stop complete", mark):
                row["reason"] = "認証が期限内に成功しない"
                break
            time.sleep(0.01)
        if terminal_a.find("-> sa-ready", mark):
            row["E12"] = first_reply(probe, 10, started)
            row["result"] = "成功" if row["E12"] else "失敗"
            row["reason"] = "" if row["E12"] else "sa-ready の後、MACsec ping に応答がない"
        elif not row["reason"]:
            row["reason"] = "sa-ready にならない"
    finally:
        # setsid で作ったプロセスグループごと止める（この probe だけに当てる）。
        subprocess.run(["kill", "-TERM", "--", f"-{probe.pid}"], stderr=subprocess.DEVNULL)
    for name, text in EVENTS.items():
        row[name] = terminal_a.find(text, mark, EVENT_RESULT.get(name, ""))
    return row


def finish(row):
    """区間（ms）を計算し、時刻を UTC の文字列に直す。"""
    spans = {"S_AUTH_ms": ("E00", "E05"), "S_KAY_ms": ("E05", "E06"), "S_MKA_ms": ("E06", "E09"),
             "S_FIRST_ms": ("E09", "E12"), "S_TOTAL_ms": ("E00", "E12"),
             "D_TERM_ms": ("T_DISC", "DISC_DONE")}
    for name, (start, stop) in spans.items():
        if row.get(start) and row.get(stop):
            row[name] = f"{(row[stop] - row[start]) * 1000:.3f}"
    for name, value in row.items():
        if isinstance(value, float):
            moment = datetime.datetime.fromtimestamp(value, datetime.timezone.utc)
            row[name] = moment.strftime("%Y-%m-%dT%H:%M:%S.%f")
    return row


def hook(command, trial):
    if command:
        subprocess.run(command, shell=True, env={**os.environ, "TRIAL": str(trial)}, check=False)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--count", type=int, required=True)
    parser.add_argument("--out", required=True)
    parser.add_argument("--op", choices=["connect", "reconnect"], default="connect")
    parser.add_argument("--both", action="store_true")
    parser.add_argument("--retries", type=int, default=1)
    parser.add_argument("--gap", type=float, default=10)
    parser.add_argument("--before")
    parser.add_argument("--after")
    args = parser.parse_args()
    terminal_a = Terminal("a")
    terminal_b = Terminal("b") if args.both else None
    if args.op == "reconnect":                # 再接続の前提（sa-ready）を作る。CSV には残さない
        mark, _ = terminal_a.choose(1)
        if not terminal_a.wait("-> sa-ready", mark, 95):
            raise SystemExit("最初の接続で sa-ready にならない")
        time.sleep(args.gap)
    good = 0
    with open(args.out, "w", encoding="utf-8", newline="") as f:
        writer = csv.DictWriter(f, FIELDS, extrasaction="ignore")
        writer.writeheader()
        for trial in range(1, args.count + 1):
            hook(args.before, trial)
            for number in range(1, args.retries + 1):
                row = attempt(terminal_a, terminal_b, args.op)
                row.update(trial=trial, attempt=number)
                if row["result"] == "成功":
                    good += 1
                    hook(args.after, trial)
                if args.op == "connect":
                    mark, row["T_DISC"] = terminal_a.choose(3)
                    row["DISC_DONE"] = terminal_a.wait("disconnect complete", mark, 10)
                    if terminal_b:
                        terminal_b.choose(3)
                finish(row)
                writer.writerow(row)
                f.flush()
                print(f"試行 {trial}-{number}: {row['result']} {row['reason']} "
                      f"S_TOTAL={row.get('S_TOTAL_ms', '-')} ms", flush=True)
                time.sleep(args.gap)
                if row["result"] == "成功":
                    break
    for terminal in (terminal_a, terminal_b):
        if terminal:
            terminal.choose(0)
            terminal.process.wait(timeout=15)
    print(f"試行 {args.count} 成功 {good} 失敗 {args.count - good}")


if __name__ == "__main__":
    main()

