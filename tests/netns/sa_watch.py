#!/usr/bin/env python3
"""MACsec の SA（AN・PN・鍵識別子・状態）を一定間隔で読み、変化を時刻付きで出す。

  sa_watch.py IFNAME SECONDS [--interval 0.05] [--csv FILE]

標準出力: SA の構成（使用中の送信 AN、SA の追加・削除・状態）が変わった時点だけの行と、
          最後に、新旧の SA が併存した時間のまとめ。
--csv:    毎回の全 SA（PN の推移を含む）。列は utc,tx_an,dir,an,pn,state,ki

KI（鍵識別子）は鍵サーバーの MI と鍵番号で、鍵の値ではない。先頭と末尾の 8 桁だけ出す。
対象の名前空間の中で root で動かす。分解能は読み取り間隔（と ip コマンドの実行時間）に限られる。
"""
import argparse
import re
import subprocess
import time

SA_LINE = re.compile(r"^\s+(\d): PN (\d+), state (\w+),(?: SSCI \w+,)? key (\w+)")


def utc(now):
    return time.strftime("%H:%M:%S", time.gmtime(now)) + ".%03d" % int(now % 1 * 1000)


def read_sas(ifname, prefix=()):
    """(使用中の送信 AN, {(方向, AN): (PN, 状態, KI)}) を返す。IF がなければ (None, {})。

    prefix は、別の名前空間で読むときの ["ip", "netns", "exec", 名前空間]。
    """
    out = subprocess.run([*prefix, "ip", "macsec", "show", ifname], capture_output=True, text=True,
                         check=False)
    tx_an, direction, sas = None, "TX", {}
    for line in out.stdout.splitlines():
        if "TXSC:" in line:
            direction, tx_an = "TX", line.split()[-1]
        elif "RXSC:" in line:
            direction = "RX"
        elif match := SA_LINE.match(line):
            an, pn, state, ki = match.groups()
            sas[(direction, an)] = (int(pn), state, ki[:8] + ".." + ki[-8:])
    return tx_an, sas


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("ifname")
    parser.add_argument("seconds", type=float)
    parser.add_argument("--interval", type=float, default=0.05)
    parser.add_argument("--csv")
    args = parser.parse_args()
    csv = open(args.csv, "w", encoding="utf-8") if args.csv else None
    if csv:
        print("utc,tx_an,dir,an,pn,state,ki", file=csv)
    previous, samples, overlap = None, 0, {}
    end = time.monotonic() + args.seconds
    while time.monotonic() < end:
        now = time.time()
        tx_an, sas = read_sas(args.ifname)
        samples += 1
        if csv:
            for (direction, an), (pn, state, ki) in sorted(sas.items()):
                print(f"{utc(now)},{tx_an},{direction},{an},{pn},{state},{ki}", file=csv)
        shape = (tx_an, tuple(sorted((key, sa[1], sa[2]) for key, sa in sas.items())))
        if shape != previous:
            text = "  ".join(f"{d}{an}({state} PN={pn} KI={ki})"
                             for (d, an), (pn, state, ki) in sorted(sas.items()))
            print(f"{utc(now)} 送信AN={tx_an} {text or 'SA なし'}", flush=True)
            previous = shape
        for direction in ("TX", "RX"):
            if sum(1 for key in sas if key[0] == direction) >= 2:
                first, _ = overlap.get(direction, (now, now))
                overlap[direction] = (first, now)
        time.sleep(args.interval)
    print(f"観測 {samples} 回（平均間隔 {args.seconds / max(samples, 1):.3f} 秒）")
    for direction, (first, last) in sorted(overlap.items()):
        print(f"{direction} SA の併存: {utc(first)} 〜 {utc(last)}（{last - first:.2f} 秒）")


if __name__ == "__main__":
    main()
