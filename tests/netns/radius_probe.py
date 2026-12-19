#!/usr/bin/env python3
"""RADIUS へ Access-Request（EAP-Response/Identity 入り）を送り、応答の有無を出す。
--disconnect のときは、RADIUS の役で、Switch へ Disconnect-Request（RFC 5176）を送る。

  radius_probe.py --source ADDR [--server 192.0.2.1] [--count 3] [--no-ma]
                  (--secret-file FILE | --random-secret) [--disconnect]

--source         送信元アドレス（その名前空間の NIC に付いていること）
--secret-file    共有秘密のファイル（値は表示しない）
--random-secret  その場で作った乱数を誤った共有秘密として使う（記録しない）
--no-ma          Message-Authenticator 属性を付けない
--disconnect     端末 A の切断を求める Disconnect-Request を --server の UDP 3799 へ送る
1 回ごとに「応答 <種別>」「応答なし（2 秒）」「待ち受けなし（ICMP）」のどれかを出す。
"""
import argparse
import hashlib
import hmac
import os
import secrets
import socket
import struct

CODES = {2: "Access-Accept", 3: "Access-Reject", 11: "Access-Challenge",
         41: "Disconnect-ACK", 42: "Disconnect-NAK"}


def attribute(kind, value):
    return struct.pack("!BB", kind, len(value) + 2) + value


def access_request(identifier, secret, source, with_ma):
    identity = b"A"
    eap = struct.pack("!BBHB", 2, 1, 5 + len(identity), 1) + identity    # Response/Identity
    attributes = (attribute(1, identity) + attribute(4, socket.inet_aton(source)) +
                  attribute(31, b"02-00-00-00-00-0A") + attribute(79, eap))
    if with_ma:
        attributes += attribute(80, b"\0" * 16)
    head = struct.pack("!BBH", 1, identifier, 20 + len(attributes)) + os.urandom(16)
    packet = head + attributes
    if with_ma:   # 値を 0 にした全体の HMAC-MD5 を、末尾の属性値に入れる
        packet = packet[:-16] + hmac.new(secret, packet, hashlib.md5).digest()
    return packet


def disconnect_request(identifier, secret):
    attributes = attribute(31, b"02-00-00-00-00-0A") + attribute(1, b"A")
    head = struct.pack("!BBH", 40, identifier, 20 + len(attributes))
    # RFC 5176: Request Authenticator は、その場所を 0 にした全体と共有秘密の MD5。
    digest = hashlib.md5(head + b"\0" * 16 + attributes + secret).digest()
    return head + digest + attributes


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--source", required=True)
    parser.add_argument("--server", default="192.0.2.1")
    parser.add_argument("--count", type=int, default=3)
    parser.add_argument("--no-ma", action="store_true")
    parser.add_argument("--disconnect", action="store_true")
    group = parser.add_mutually_exclusive_group(required=True)
    group.add_argument("--secret-file")
    group.add_argument("--random-secret", action="store_true")
    args = parser.parse_args()
    if args.random_secret:
        secret = secrets.token_hex(16).encode()
    else:
        with open(args.secret_file, "rb") as f:
            secret = f.read().strip()
    answered = 0
    for number in range(1, args.count + 1):
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
            sock.bind((args.source, 0))
            sock.settimeout(2)
            if args.disconnect:
                packet = disconnect_request(number, secret)
            else:
                packet = access_request(number, secret, args.source, not args.no_ma)
            sock.connect((args.server, 3799 if args.disconnect else 1812))
            sock.send(packet)
            try:
                reply = sock.recv(4096)
                answered += 1
                print(f"{number}: 応答 {CODES.get(reply[0], reply[0])}")
            except socket.timeout:
                print(f"{number}: 応答なし（2 秒）")
            except ConnectionRefusedError:
                print(f"{number}: 待ち受けなし（ICMP）")
    print(f"送信 {args.count} 応答 {answered}")


if __name__ == "__main__":
    main()
