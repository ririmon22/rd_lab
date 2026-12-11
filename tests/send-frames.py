#!/usr/bin/env python3
"""インターフェースから試験用フレームを送る（Switch 入力の観測用）。

使い方: send-frames.py IFNAME DST_MAC CLASS COUNT
CLASS: macsec（EtherType 0x88e5。SecTAG/ICV が不正なので受信側は破棄する）
       mka   （EAPOL type 5 で本文は無意味。MKA の ICV 検査で失敗する）
       plain （ローカル実験用 EtherType 0x88b5）
ペイロードに ASCII のマーカーを入れ、捕捉と突き合わせられるようにする。
"""
import socket
import struct
import sys
import time

ETHERTYPES = {"macsec": 0x88E5, "mka": 0x888E, "plain": 0x88B5}


def main() -> int:
    ifname, dst, cls, count = sys.argv[1], sys.argv[2], sys.argv[3], int(sys.argv[4])
    with open(f"/sys/class/net/{ifname}/address", encoding="ascii") as f:
        src = f.read().strip()
    header = bytes.fromhex(dst.replace(":", "")) + bytes.fromhex(src.replace(":", ""))
    header += struct.pack("!H", ETHERTYPES[cls])
    body = b"RDLAB-PROBE-" + cls.encode() + b"-" + ifname.encode()
    if cls == "mka":
        body = struct.pack("!BBH", 3, 5, len(body)) + body
    frame = (header + body).ljust(60, b"\0")
    sock = socket.socket(socket.AF_PACKET, socket.SOCK_RAW)
    sock.bind((ifname, 0))
    for _ in range(count):
        sock.send(frame)
        time.sleep(0.02)
    return 0


if __name__ == "__main__":
    sys.exit(main())
