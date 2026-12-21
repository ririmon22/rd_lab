#!/usr/bin/env python3
"""SAK の更新を繰り返し起こし、試行ごとに SA の切り替えと通信断を CSV に残す。

  rekey.py --count N --out FILE --side a|b [--trigger switch|terminal] [--pre 10] [--post 20]
           [--gap 15] [--interval 0.01] [--next-pn 3221225728] [--keep-ping DIR]

MACsec は Switch で終端するので、SAK はリンク（端末 A－Switch、端末 B－Switch）ごとに独立している。
--side は更新するリンク、--trigger は PN を進める側（switch = Switch の macsec-a・macsec-b、
terminal = 端末の macsec0）。どちらでも SAK を作り直して配るのは鍵サーバーの Switch。

1 試行: 両方向の ping を流し始める → --pre 秒 → 使用中の送信 SA の次の PN を --next-pn
        （既定 0xC0000100。wpa_supplicant の更新の閾値 0xC0000000 の少し上）に進める →
        --post 秒 → ping を止めて集計 → --gap 秒待つ
両端が sa-ready であること。鍵は扱わない（PN の変更は `ip macsec set ... pn N on`）。root で動かす。

CSV の列: trial, side, trigger, t_op（PN を変えた時刻 UTC）, result, other_link（もう一方のリンクの SA。
「不変」が期待）, end ごと（terminal・switch）に old_an/new_an、switch（PN の変更から送信 AN の切り替え
までの秒）、retire（切り替えから旧 SA が消えるまでの秒）、ping の方向ごと（a = A→B、b = B→A）に loss/sent（切り替えの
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


def link_end(link, end):
    """リンクの片端の (MACsec IF の名前, 名前空間で実行する前置き) を返す。"""
    if end == "switch":
        return f"macsec-{link}", ["ip", "netns", "exec", "rd-sw"]
    return "macsec0", in_namespace(link)


def key_identifiers(link):
    """Switch から見た、リンクの SA と鍵識別子の組を返す。"""
    _, sas = read_sas(*link_end(link, "switch"))
    return {key: ki for key, (_, _, ki) in sas.items()}


class Watcher(threading.Thread):
    """リンクの片端の SA の構成が変わった時刻を記録する。"""

    def __init__(self, link, end):
        super().__init__(daemon=True)
        self.interface, self.prefix = link_end(link, end)
        self.changes, self.running = [], True
        self.start()

    def run(self):
        while self.running:
            now = time.time()
            tx_an, sas = read_sas(self.interface, self.prefix)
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
    parser.add_argument("--trigger", choices=["switch", "terminal"], default="switch")
    parser.add_argument("--pre", type=float, default=10)
    parser.add_argument("--post", type=float, default=20)
    parser.add_argument("--gap", type=float, default=15)
    parser.add_argument("--interval", type=float, default=0.01)
    parser.add_argument("--next-pn", type=int, default=0xC0000100)
    parser.add_argument("--keep-ping", help="ping の生の出力を残すディレクトリ")
    args = parser.parse_args()
    directory = args.keep_ping or tempfile.mkdtemp(prefix="rekey-")
    other = "b" if args.side == "a" else "a"
    names = [f"{end}_{column}" for end in ("terminal", "switch")
             for column in ("old_an", "new_an", "switch", "retire")]
    names += [f"{side}_{column}" for side in "ab" for column in
              ("loss", "sent", "gap", "rtt_before", "rtt_after", "ipdv_before", "ipdv_after")]
    with open(args.out, "w", encoding="utf-8", newline="") as f:
        writer = csv.DictWriter(f, ["trial", "side", "trigger", "t_op", "result", "other_link",
                                    *names])
        writer.writeheader()
        for trial in range(1, args.count + 1):
            watchers = {end: Watcher(args.side, end) for end in ("terminal", "switch")}
            other_before = key_identifiers(other)
            pings = []
            for side in "ab":
                with open(f"{directory}/ping-{trial}-{side}.txt", "w", encoding="utf-8") as output:
                    pings.append(subprocess.Popen(
                        [*in_namespace(side), "ping", "-D", "-n", "-i", str(args.interval),
                         "-I", "macsec0", PEER[side]], stdout=output))
            time.sleep(args.pre)
            interface, prefix = link_end(args.side, args.trigger)
            an, _ = read_sas(interface, prefix)
            t_op = time.time()
            subprocess.run([*prefix, "ip", "macsec", "set", interface, "tx", "sa",
                            an, "pn", str(args.next_pn), "on"], check=True)
            time.sleep(args.post)
            for process in pings:
                process.terminate()
                process.wait()
            other_after = key_identifiers(other)
            row = {"trial": trial, "side": args.side, "trigger": args.trigger, "result": "更新",
                   "other_link": "不変" if other_before and other_before == other_after
                   else "変化または SA なし",
                   "t_op": datetime.datetime.fromtimestamp(t_op, datetime.timezone.utc)
                   .strftime("%Y-%m-%dT%H:%M:%S.%f")}
            centers = []
            for end, watcher in watchers.items():
                watcher.running = False
                old, new, switched, retired = watcher.summary(t_op)
                row[f"{end}_old_an"], row[f"{end}_new_an"] = old, new
                if not switched or not retired:
                    row["result"] = "更新なし" if not switched else "旧 SA が残った"
                    continue
                centers.append(switched)
                row[f"{end}_switch"] = f"{switched - t_op:.3f}"
                row[f"{end}_retire"] = f"{retired - switched:.3f}"
            for side in "ab" if centers else "":
                for name, value in ping_summary(f"{directory}/ping-{trial}-{side}.txt",
                                                centers[0], t_op).items():
                    row[f"{side}_{name}"] = value
            writer.writerow(row)
            f.flush()
            print(f"試行 {trial}: {row['result']} リンク {args.side}: "
                  f"AN{row['switch_old_an']}→{row['switch_new_an']} "
                  f"切替 {row.get('switch_switch', '-')} 秒 "
                  f"退役 {row.get('switch_retire', '-')} 秒 "
                  f"他リンク {row['other_link']} "
                  f"欠落 A→B {row.get('a_loss', '-')}/{row.get('a_sent', '-')} "
                  f"B→A {row.get('b_loss', '-')}/{row.get('b_sent', '-')}", flush=True)
            if trial < args.count:
                time.sleep(args.gap)


if __name__ == "__main__":
    main()
