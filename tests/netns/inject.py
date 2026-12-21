#!/usr/bin/env python3
"""タグ付き・別 EtherType・送信元を偽ったフレームを送る（send-frames.py にない種類）。

  inject.py IFNAME KIND [--dst MAC] [--src MAC] [--count 10] [--pcap FILE --from MAC] [--flip-sci]

KIND（括弧内は試験仕様書 TC-SEC-014 の番号）:
  vlan0-macsec vlan10-macsec (F1)   vlan0-mka vlan10-mka (F2)   vlan0-ip vlan10-ip (F3)
  qinq-ip (F4)   ip-bcast ip-mcast ip6-mcast arp-bcast (F5)   eapol0 (F6)
  eapol-start                       EAPOL-Start（端末の再認証を起こす）
  plain macsec                      タグなし（--src で送信元を偽るとき）
  pcap-mka pcap-macsec              --pcap の中で --from が送った最後の MKPDU / MACsec フレームを
                                    使う。--src があれば送信元 MAC と SCI の MAC を書き換える。
                                    --flip-sci は SCI のポート番号の最後の 1 バイトを反転する
鍵は扱わない。書き換えたフレームの ICV は計算し直さない（受信側で不正になる）。
中身には RDLAB-INJ-<KIND> のマーカーを入れる（pcap-* を除く）。root で、名前空間の中で動かす。
"""
import argparse
import socket
import struct
import time


def mac(text):
    return bytes.fromhex(text.replace(":", ""))


def ether(kind):
    return struct.pack("!H", kind)


def vlan(tpid, vid):
    return ether(tpid) + struct.pack("!H", vid)


def ip_body(marker):
    """UDP ポート 9（discard）宛ての最小の IPv4 パケット（198.18.40.1 → 198.18.40.255）。"""
    udp = struct.pack("!HHHH", 9, 9, 8 + len(marker), 0) + marker
    head = struct.pack("!BBHHHBBH4s4s", 0x45, 0, 20 + len(udp), 1, 0, 64, 17, 0,
                       bytes([198, 18, 40, 1]), bytes([198, 18, 40, 255]))
    total = sum(struct.unpack("!10H", head))
    total = (total & 0xFFFF) + (total >> 16)
    total = (total & 0xFFFF) + (total >> 16)
    return head[:10] + struct.pack("!H", 0xFFFF - total) + head[12:] + udp


def build(kind, dst):
    """(宛先 MAC, EtherType 以降) を返す。"""
    marker = b"RDLAB-INJ-" + kind.encode()
    bcast, pae = b"\xff" * 6, mac("01:80:c2:00:00:03")
    macsec = ether(0x88E5) + marker
    mka = ether(0x888E) + struct.pack("!BBH", 3, 5, len(marker)) + marker
    ip = ether(0x0800) + ip_body(marker)
    table = {
        "vlan0-macsec": (dst, vlan(0x8100, 0) + macsec),
        "vlan10-macsec": (dst, vlan(0x8100, 10) + macsec),
        "vlan0-mka": (pae, vlan(0x8100, 0) + mka),
        "vlan10-mka": (pae, vlan(0x8100, 10) + mka),
        "vlan0-ip": (dst, vlan(0x8100, 0) + ip),
        "vlan10-ip": (dst, vlan(0x8100, 10) + ip),
        "qinq-ip": (dst, vlan(0x88A8, 20) + vlan(0x8100, 10) + ip),
        "ip-bcast": (bcast, ip),
        "ip-mcast": (mac("01:00:5e:00:00:fb"), ip),
        "ip6-mcast": (mac("33:33:00:00:00:01"), ether(0x86DD) + b"\x60" + b"\0" * 39 + marker),
        "arp-bcast": (bcast, ether(0x0806) + marker),
        "eapol0": (dst, ether(0x888E) + struct.pack("!BBH", 2, 0, len(marker)) + marker),
        "eapol-start": (dst, ether(0x888E) + struct.pack("!BBH", 2, 1, 0)),
        "plain": (dst, ether(0x88B5) + marker),
        "macsec": (dst, macsec),
    }
    return table[kind]


def last_from_pcap(path, sender, ethertype, packet_type=None):
    """pcap（マイクロ秒形式、リトルエンディアン）から、条件に合う最後のフレームを返す。"""
    with open(path, "rb") as f:
        data = f.read()
    offset, found = 24, None
    while offset + 16 <= len(data):
        length = struct.unpack("<I", data[offset + 8:offset + 12])[0]
        frame = data[offset + 16:offset + 16 + length]
        offset += 16 + length
        if frame[6:12] == sender and frame[12:14] == ether(ethertype) and \
                (packet_type is None or frame[15] == packet_type):
            found = frame
    if found is None:
        raise SystemExit(f"{path} に該当するフレームがない")
    return found


def rewrite(frame, src, flip_sci):
    """送信元 MAC と、フレームに載っている SCI（MAC 6 バイト＋ポート 2 バイト）を書き換える。"""
    frame = bytearray(frame)
    # SCI の位置: MACsec は SecTAG の PN の後（20）、MKPDU は Basic Parameter Set の 5 バイト目（22）。
    sci = 20 if frame[12:14] == ether(0x88E5) else 22
    if src:
        frame[6:12] = src
        frame[sci:sci + 6] = src
    if flip_sci:
        frame[sci + 7] ^= 0xFF
    return bytes(frame)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("ifname")
    parser.add_argument("kind")
    parser.add_argument("--dst", default="ff:ff:ff:ff:ff:ff")
    parser.add_argument("--src")
    parser.add_argument("--count", type=int, default=10)
    parser.add_argument("--pcap")
    parser.add_argument("--from", dest="sender")
    parser.add_argument("--flip-sci", action="store_true")
    args = parser.parse_args()
    src = mac(args.src) if args.src else None
    if args.kind == "pcap-mka":
        frame = rewrite(last_from_pcap(args.pcap, mac(args.sender), 0x888E, 5), src, args.flip_sci)
    elif args.kind == "pcap-macsec":
        frame = rewrite(last_from_pcap(args.pcap, mac(args.sender), 0x88E5), src, args.flip_sci)
    else:
        if src is None:
            with open(f"/sys/class/net/{args.ifname}/address", encoding="ascii") as f:
                src = mac(f.read().strip())
        dst, rest = build(args.kind, mac(args.dst))
        frame = (dst + src + rest).ljust(60, b"\0")
    with socket.socket(socket.AF_PACKET, socket.SOCK_RAW) as sock:
        sock.bind((args.ifname, 0))
        for _ in range(args.count):
            sock.send(frame)
            time.sleep(0.02)
    print(f"{args.kind}: {args.count} 件送信 dst={frame[:6].hex(':')} src={frame[6:12].hex(':')} "
          f"type={frame[12:14].hex()} len={len(frame)}")


if __name__ == "__main__":
    main()
