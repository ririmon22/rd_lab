#!/usr/bin/env python3
"""捕捉から MKPDU（EAPOL type 5）の送信間隔と中身の構成を出す。

  mka_pcap.py PCAP [--src MAC] [--summary]

1 行 = 1 MKPDU: 時刻（UTC）、送信元、同じ送信元の前回からの間隔（秒）、MN、送信者の MI、
鍵サーバーフラグ（KS）、優先度、CKN の長さ、載っているパラメータセット。
  Live/Pot = 相手一覧（Live Peer List / Potential Peer List）の件数と、相手ごとの [MI/MN]、SAKUse = 使用中の鍵（L=最新、O=旧。AN/KN と、受信 rx・送信 tx のビット）、
  DistSAK = 配った SAK の AN/KN/長さ
--summary は送信元ごとの間隔の集計だけを出す。
MI は公開の識別子で、先頭 8 桁だけ出す。CKN・ICV・包まれた SAK の値は出さない（長さだけ）。構成は wpa_supplicant 2.12 の形式に基づく。
"""
import argparse
import statistics
import struct
import time


def frames(path):
    with open(path, "rb") as f:
        data = f.read()
    divisor = 1e9 if data[:4] == b"\x4d\x3c\xb2\xa1" else 1e6
    offset = 24
    while offset + 16 <= len(data):
        sec, frac, length, _ = struct.unpack("<IIII", data[offset:offset + 16])
        yield sec + frac / divisor, data[offset + 16:offset + 16 + length]
        offset += 16 + length


def parse(body):
    """MKPDU の本体から (MN, 説明の文字列, 配られた SAK の KN または None) を返す。"""
    length = (body[2] & 0x0F) << 8 | body[3]
    mn = struct.unpack("!I", body[24:28])[0]
    parts = [f"MI={body[12:16].hex()} KS={body[2] >> 7} prio={body[1]} CKN長={length - 28}"]
    dist_kn = None
    offset = 4 + (length + 3 & ~3)
    while offset + 4 <= len(body) - 16:          # 最後の 16 バイトは ICV
        kind, flags = body[offset], body[offset + 1]
        length = (body[offset + 2] & 0x0F) << 8 | body[offset + 3]
        content = body[offset + 4:offset + 4 + length]
        if kind in (1, 2):
            peers = " ".join(f"{content[i:i + 4].hex()}/{int.from_bytes(content[i + 12:i + 16], 'big')}"
                             for i in range(0, length - 15, 16))
            parts.append(f"{'Live' if kind == 1 else 'Pot'}={length // 16}[{peers}]")
        elif kind == 3 and length >= 40:
            latest, old = struct.unpack("!I", content[12:16])[0], struct.unpack("!I", content[32:36])[0]
            parts.append(f"SAKUse[L:AN{flags >> 6}/KN{latest} tx{flags >> 5 & 1}rx{flags >> 4 & 1} "
                         f"O:AN{flags >> 2 & 3}/KN{old} tx{flags >> 1 & 1}rx{flags & 1}]")
        elif kind == 4 and length >= 28:
            dist_kn = struct.unpack("!I", content[:4])[0]
            parts.append(f"DistSAK[AN{flags >> 6}/KN{dist_kn} 長さ{length}]")
        else:
            parts.append(f"type{kind}[長さ{length}]")
        offset += 4 + (length + 3 & ~3)
    return mn, " ".join(parts), dist_kn


def mkpdus(path, src=None):
    """(時刻, 送信元 MAC, MN, 説明, 配られた KN) を順に返す。"""
    for when, frame in frames(path):
        if frame[12:14] != b"\x88\x8e" or frame[15] != 5 or (src and frame[6:12].hex(":") != src):
            continue
        body = frame[18:18 + struct.unpack("!H", frame[16:18])[0]]
        if len(body) >= 48:
            yield (when, frame[6:12].hex(":"), *parse(body))


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("pcap")
    parser.add_argument("--src")
    parser.add_argument("--summary", action="store_true")
    args = parser.parse_args()
    last, gaps, backwards = {}, {}, 0
    for when, sender, mn, text, _ in mkpdus(args.pcap, args.src):
        gap = when - last[sender][0] if sender in last else None
        if gap is not None:
            gaps.setdefault(sender, []).append(gap)
            backwards += mn <= last[sender][1]
        last[sender] = (when, mn)
        if not args.summary:
            clock = time.strftime("%H:%M:%S", time.gmtime(when)) + ".%03d" % int(when % 1 * 1000)
            print(f"{clock} {sender} 間隔={'-' if gap is None else '%.3f' % gap} MN={mn} {text}")
    for sender, values in gaps.items():
        print(f"集計 {sender}: {len(values) + 1} 件 間隔 最小={min(values):.3f} "
              f"中央値={statistics.median(values):.3f} 最大={max(values):.3f} 秒")
    print(f"MN が増えなかった MKPDU（MI を作り直した場合を含む）: {backwards} 件")


if __name__ == "__main__":
    main()
