#!/usr/bin/env python3
"""SAK の更新を繰り返し起こし、試行ごとに SA の切り替えと通信断を CSV に残す。

  rekey.py --count N --out FILE --side a|b [--pre 10] [--post 20] [--gap 15] [--interval 0.01]
           [--next-pn 3221225728] [--keep-ping DIR]

1 試行: 両方向の ping を流し始める → --pre 秒 → --side の使用中の送信 SA の次の PN を --next-pn
        （既定 0xC0000100。wpa_supplicant の更新の閾値 0xC0000000 の少し上）に進める →
        --post 秒 → ping を止めて集計 → --gap 秒待つ
両端が sa-ready であること。鍵は扱わない（PN の変更は `ip macsec set ... pn N on`）。root で動かす。

CSV の列: trial, t_op（PN を変えた時刻 UTC）, result, side ごとに old_an/new_an、switch（PN の変更から
送信 AN の切り替えまでの秒）、retire（切り替えから旧 SA が消えるまでの秒）、方向ごとに loss/sent（切り替えの
前後 5 秒の欠落 / 送信）、gap（切り替えの前後 1 秒の応答の最大間隔、秒）、rtt_before/rtt_after（更新前と
更新後の RTT の中央値、ms）、ipdv_before/ipdv_after（連続する RTT の差の絶対値の平均、ms）
"""
import argparse
import csv
import datetime
import re
import statistics
import subprocess
import tempfile
import threading
import time

from sa_watch import read_sas

PEER = {"a": "198.18.30.12", "b": "198.18.30.11"}
REPLY = re.compile(r"\[(\d+\.\d+)\] .*icmp_seq=(\d+) .*time=([\d.]+) ms")


def in_namespace(side):
    return ["ip", "netns", "exec", f"rd-{side}"]


class Watcher(threading.Thread):
    """片側の SA の構成が変わった時刻を記録する。"""

    def __init__(self, side):
        super().__init__(daemon=True)
        self.side, self.changes, self.running = side, [], True
        self.start()

    def run(self):
        while self.running:
            now = time.time()
            tx_an, sas = read_sas("macsec0", in_namespace(self.side))
            shape = (tx_an, frozenset(an for direction, an in sas if direction == "TX"),
                     frozenset(an for direction, an in sas if direction == "RX"))
            if not self.changes or self.changes[-1][1] != shape:
                self.changes.append((now, shape))
            time.sleep(0.02)

    def summary(self, t_op):
        """(旧 AN, 新 AN, 切り替えの時刻, 旧 SA が消えた時刻) を返す。切り替わらなければ None を含む。"""
        before = [shape for when, shape in self.changes if when <= t_op]
        old = before[-1][0] if before else None
        switched = next(((when, shape[0]) for when, shape in self.changes
                         if when > t_op and shape[0] != old), (None, None))
        retired = next((when for when, shape in self.changes if switched[0] and
                        when >= switched[0] and old not in shape[1] | shape[2]), None)
        return old, switched[1], switched[0], retired


def ping_summary(path, center, t_op):
    """切り替え（center）の前後の欠落・最大間隔と、更新の前後の RTT を返す。

    欠落は、前後 5 秒に応答があった最初と最後の icmp_seq の間で、応答がない番号の数。送信の間隔は
    指定からわずかにずれるので、経過時間からは番号を求めない。
    """
    with open(path, encoding="utf-8") as f:
        replies = [(float(t), int(seq), float(rtt)) for t, seq, rtt in REPLY.findall(f.read())]
    window = {seq for t, seq, _ in replies if center - 5 <= t <= center + 5}
    sent = max(window) - min(window) + 1 if window else 0
    near = [t for t, _, _ in replies if center - 1 <= t <= center + 1]
    result = {"loss": sent - len(window), "sent": sent,
              "gap": f"{max((b - a for a, b in zip(near, near[1:])), default=-1):.4f}"}
    for name, rtts in (("before", [r for t, _, r in replies if t < t_op]),
                       ("after", [r for t, _, r in replies if t > center + 5])):
        if len(rtts) > 1:
            result[f"rtt_{name}"] = f"{statistics.median(rtts):.3f}"
            result[f"ipdv_{name}"] = \
                f"{statistics.mean(abs(b - a) for a, b in zip(rtts, rtts[1:])):.3f}"
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--count", type=int, required=True)
    parser.add_argument("--out", required=True)
    parser.add_argument("--side", choices=["a", "b"], required=True)
    parser.add_argument("--pre", type=float, default=10)
    parser.add_argument("--post", type=float, default=20)
    parser.add_argument("--gap", type=float, default=15)
    parser.add_argument("--interval", type=float, default=0.01)
    parser.add_argument("--next-pn", type=int, default=0xC0000100)
    parser.add_argument("--keep-ping", help="ping の生の出力を残すディレクトリ")
    args = parser.parse_args()
    directory = args.keep_ping or tempfile.mkdtemp(prefix="rekey-")
    names = [f"{side}_{column}" for side in "ab" for column in
             ("old_an", "new_an", "switch", "retire", "loss", "sent", "gap", "rtt_before",
              "rtt_after", "ipdv_before", "ipdv_after")]
    with open(args.out, "w", encoding="utf-8", newline="") as f:
        writer = csv.DictWriter(f, ["trial", "t_op", "result", *names])
        writer.writeheader()
        for trial in range(1, args.count + 1):
            watchers = {side: Watcher(side) for side in "ab"}
            pings = []
            for side in "ab":
                with open(f"{directory}/ping-{trial}-{side}.txt", "w", encoding="utf-8") as output:
                    pings.append(subprocess.Popen(
                        [*in_namespace(side), "ping", "-D", "-n", "-i", str(args.interval),
                         "-I", "macsec0", PEER[side]], stdout=output))
            time.sleep(args.pre)
            an, _ = read_sas("macsec0", in_namespace(args.side))
            t_op = time.time()
            subprocess.run([*in_namespace(args.side), "ip", "macsec", "set", "macsec0", "tx", "sa",
                            an, "pn", str(args.next_pn), "on"], check=True)
            time.sleep(args.post)
            for process in pings:
                process.terminate()
                process.wait()
            row = {"trial": trial, "result": "更新",
                   "t_op": datetime.datetime.fromtimestamp(t_op, datetime.timezone.utc)
                   .strftime("%Y-%m-%dT%H:%M:%S.%f")}
            for side, watcher in watchers.items():
                watcher.running = False
                old, new, switched, retired = watcher.summary(t_op)
                row[f"{side}_old_an"], row[f"{side}_new_an"] = old, new
                if not switched or not retired:
                    row["result"] = "更新なし" if not switched else "旧 SA が残った"
                    continue
                row[f"{side}_switch"] = f"{switched - t_op:.3f}"
                row[f"{side}_retire"] = f"{retired - switched:.3f}"
                for name, value in ping_summary(f"{directory}/ping-{trial}-{side}.txt",
                                                switched, t_op).items():
                    row[f"{side}_{name}"] = value
            writer.writerow(row)
            f.flush()
            print(f"試行 {trial}: {row['result']} A:AN{row['a_old_an']}→{row['a_new_an']} "
                  f"切替 {row.get('a_switch', '-')} 秒 退役 {row.get('a_retire', '-')} 秒 "
                  f"欠落 A→B {row.get('a_loss', '-')}/{row.get('a_sent', '-')} "
                  f"B→A {row.get('b_loss', '-')}/{row.get('b_sent', '-')}", flush=True)
            if trial < args.count:
                time.sleep(args.gap)


if __name__ == "__main__":
    main()
