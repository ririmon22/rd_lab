#!/usr/bin/env python3
"""EAP 由来の MKA 鍵を、製品とは別の実装で導出し、回線上の MKPDU と照合する（試験用）。

    eap_mka_keys.py --radius PCAP --secret FILE --mka PCAP [--mka PCAP]
                    --mac STATION=SWITCH --patterns FILE [--scan 名前=PID ...]

RADIUS の Access-Accept から MS-MPPE の鍵（MSK）と EAP-Key-Name（EAP Session-Id）を読み、
IEEE 802.1X の鍵導出（AES-CMAC の KDF。hostapd・wpa_supplicant の src/pae/ieee802_1x_key.c と
同じ入力）で CAK、CKN、ICK、KEK を計算する。MKPDU の CKN と ICV を照合し、配布された SAK を
KEK で開いて長さを調べる。--scan を付けると、動いているプロセスのメモリーに各セッションの鍵が
残っているかを探す（見つかった数だけを出す）。

標準出力には、鍵の値を出さない（長さ、一致したか、CKN の先頭だけ）。漏洩の検査に使う鍵の値は
--patterns のファイル（0600）に 16 進で書く。呼び出し側は、試験の秘密と一緒に消すこと。
"""
import argparse
import hashlib
import os
import struct
import subprocess
import sys

VENDOR_MICROSOFT = 311
MS_MPPE_SEND_KEY, MS_MPPE_RECV_KEY = 16, 17
ATTR_USER_NAME, ATTR_VENDOR, ATTR_CALLING_STATION, ATTR_EAP_KEY_NAME = 1, 26, 31, 102
ACCESS_REQUEST, ACCESS_ACCEPT = 1, 2


def packets(path):
    """pcap（Ethernet）のフレームを順に返す。"""
    with open(path, "rb") as f:
        data = f.read()
    order = "<" if data[:4] in (b"\xd4\xc3\xb2\xa1", b"\x4d\x3c\xb2\xa1") else ">"
    pos = 24
    while pos + 16 <= len(data):
        length = struct.unpack(order + "I", data[pos + 8:pos + 12])[0]
        yield data[pos + 16:pos + 16 + length]
        pos += 16 + length


def openssl(args, data):
    return subprocess.run(["openssl", *args], input=data, capture_output=True, check=True).stdout


def cmac(key, data):
    out = openssl(["mac", "-cipher", f"AES-{len(key) * 8}-CBC", "-macopt", "hexkey:" + key.hex(), "-in", "/dev/stdin", "CMAC"], data)
    return bytes.fromhex(out.decode().strip())


def kdf(key, label, context, bits):
    out = b""
    for i in range((bits + 127) // 128):
        out += cmac(key, bytes([i + 1]) + label + b"\0" + context + struct.pack(">H", bits))
    return out


def unwrap(kek, wrapped):
    """RFC 3394 の AES Key Unwrap。検査値が合わなければ None。"""
    count = len(wrapped) // 8 - 1
    a, r = wrapped[:8], [wrapped[8 * i:8 * i + 8] for i in range(1, count + 1)]
    for j in range(5, -1, -1):
        for i in range(count, 0, -1):
            x = bytes(p ^ q for p, q in zip(a, struct.pack(">Q", count * j + i)))
            b = openssl(["enc", "-d", f"-aes-{len(kek) * 8}-ecb", "-K", kek.hex(), "-nopad"], x + r[i - 1])
            a, r[i - 1] = b[:8], b[8:]
    return b"".join(r) if a == b"\xa6" * 8 else None


def attributes(packet):
    pos = 20
    while pos + 2 <= len(packet):
        kind, length = packet[pos], packet[pos + 1]
        if length < 2:
            return
        yield kind, packet[pos + 2:pos + length]
        pos += length


def mppe_key(secret, authenticator, value):
    """RFC 2548 2.4.2 の暗号化を解く。value は Salt（2 バイト）から。"""
    salt, cipher = value[:2], value[2:]
    plain, previous = b"", authenticator + salt
    for i in range(0, len(cipher), 16):
        pad = hashlib.md5(secret + previous).digest()
        block = cipher[i:i + 16]
        plain += bytes(p ^ q for p, q in zip(block, pad))
        previous = block
    return plain[1:1 + plain[0]]


def accepts(path, secret):
    """Access-Accept ごとに、端末の MAC、利用者名、MSK、EAP Session-Id、属性番号を返す。"""
    requests = {}
    for frame in packets(path):
        if frame[12:14] != b"\x08\x00" or frame[23] != 17:
            continue
        ihl = (frame[14] & 15) * 4
        udp = frame[14 + ihl:]
        sport, dport = struct.unpack(">HH", udp[:4])
        payload = udp[8:struct.unpack(">H", udp[4:6])[0]]
        if payload[0] == ACCESS_REQUEST:
            requests[(sport, payload[1])] = payload
        elif payload[0] == ACCESS_ACCEPT:
            request = requests[(dport, payload[1])]
            asked = dict(attributes(request))
            result = {"send": b"", "recv": b"", "sid": b"", "kinds": [],
                      "asked": asked.get(ATTR_EAP_KEY_NAME),
                      "user": asked.get(ATTR_USER_NAME, b"").decode(),
                      "mac": asked.get(ATTR_CALLING_STATION, b"").decode().replace("-", "").lower()}
            for kind, value in attributes(payload):
                if kind == ATTR_VENDOR:
                    vendor = struct.unpack(">I", value[:4])[0]
                    result["kinds"].append(f"{vendor}:{value[4]}")
                    if vendor == VENDOR_MICROSOFT and value[4] in (MS_MPPE_SEND_KEY, MS_MPPE_RECV_KEY):
                        name = "send" if value[4] == MS_MPPE_SEND_KEY else "recv"
                        result[name] = mppe_key(secret, request[4:20], value[6:])
                else:
                    result["kinds"].append(str(kind))
                    if kind == ATTR_EAP_KEY_NAME:
                        result["sid"] = value
            yield result


def mkpdus(paths):
    for path in paths:
        for frame in packets(path):
            if frame[12:14] == b"\x88\x8e" and frame[15] == 5:
                end = 18 + struct.unpack(">H", frame[16:18])[0]
                body = frame[18:end]
                length = struct.unpack(">H", body[2:4])[0] & 0x0FFF
                yield {"src": frame[6:12], "frame": frame[:end], "ckn": body[32:4 + length],
                       "server": bool(body[2] & 0x80), "sets": body[4 + (length + 3 & ~3):-16]}


def distributed_sak(sets):
    """パラメータ集合から Distributed SAK（種別 4）の (暗号スイート ID, 包まれた SAK) を返す。"""
    pos = 0
    while pos + 4 <= len(sets):
        length = struct.unpack(">H", sets[pos + 2:pos + 4])[0] & 0x0FFF
        if sets[pos] == 4 and length >= 28:
            body = sets[pos + 8:pos + 4 + length]
            return ("既定（GCM-AES-128）", body) if length == 28 else (body[:8].hex(), body[8:])
        pos += 4 + (length + 3 & ~3)
    return None


def writable_memory(pid):
    """プロセスの書き込み可能な領域を順に返す。"""
    with open(f"/proc/{pid}/maps", encoding="ascii") as maps, open(f"/proc/{pid}/mem", "rb", 0) as mem:
        for line in maps:
            span, mode = line.split()[:2]
            if mode.startswith("rw"):
                start, end = (int(x, 16) for x in span.split("-"))
                try:
                    mem.seek(start)
                    yield mem.read(end - start)
                except OSError:
                    continue


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--radius", required=True)
    parser.add_argument("--secret", required=True)
    parser.add_argument("--mka", action="append", required=True)
    parser.add_argument("--mac", action="append", required=True, help="端末の MAC=Switch のポートの MAC")
    parser.add_argument("--patterns", required=True)
    parser.add_argument("--scan", action="append", default=[], help="名前=PID")
    args = parser.parse_args()
    with open(args.secret, "rb") as f:
        secret = f.read().strip()
    switch_mac = {a.replace(":", "").lower(): bytes.fromhex(b.replace(":", "")) for a, b in (m.split("=") for m in args.mac)}
    pdus = list(mkpdus(args.mka))
    keys, good, sessions = [], True, []
    for number, accept in enumerate(accepts(args.radius, secret), 1):
        msk, sid = accept["recv"] + accept["send"], accept["sid"]
        # 形: 要求の EAP-Key-Name、MSK と Session-Id の長さ、Accept の属性番号（EMSK がないことの確認）
        print(f"accept {number} user={accept['user']} request_key_name={accept['asked'].hex() if accept['asked'] is not None else 'なし'} "
              f"msk_len={len(msk)} session_id_len={len(sid)} type={sid[:1].hex() or '-'} session={sid[1:5].hex() or '-'} attributes={','.join(accept['kinds'])}")
        if len(msk) != 64 or len(sid) != 13:
            continue
        station, switch = bytes.fromhex(accept["mac"]), switch_mac[accept["mac"]]
        macs = min(station, switch) + max(station, switch)
        cak = kdf(msk[:16], b"IEEE8021 EAP CAK", macs, 128)
        ckn = kdf(msk[:16], b"IEEE8021 EAP CKN", sid + macs, 128)
        kek, ick = kdf(cak, b"IEEE8021 KEK", ckn, 128), kdf(cak, b"IEEE8021 ICK", ckn, 128)
        keys += [msk, msk[:32], msk[32:], msk[:16], cak, kek, ick]
        named = {"MSK": msk[:16], "MSK後半": msk[32:48], "CAK": cak, "KEK": kek, "ICK": ick}
        sessions.append((f"{accept['user']}/{sid[1:5].hex()}", named))
        for name, mac in (("端末", station), ("Switch", switch)):
            mine = [p for p in pdus if p["src"] == mac and p["ckn"] == ckn]
            icv = [p for p in mine if cmac(ick, p["frame"][:-16]) == p["frame"][-16:]]
            servers = sum(p["server"] for p in mine)
            print(f"  {name}: CKN={ckn[:4].hex()}… の MKPDU {len(mine)} 件、ICV 一致 {len(icv)} 件、Key Server の印 {servers} 件")
            good = good and bool(mine) and len(icv) == len(mine)
            saks = {}
            for p in mine:
                found = distributed_sak(p["sets"])
                if found:
                    saks[found[1]] = found[0]
            for wrapped, suite in saks.items():
                sak = unwrap(kek, wrapped)
                print(f"  {name}: 配布した SAK: 暗号スイート={suite} SAK の長さ={len(sak) * 8 if sak else '復元できない'} bit")
                good = good and sak is not None
                keys += [sak] if sak else []
                named["SAK"] = sak or b"\0" * 99
    with open(os.open(args.patterns, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600), "w") as f:
        # 続けた 16 進と、OSS のダンプの形（空白区切り）の両方
        f.writelines(sorted({(k.hex(" ") if sep else k.hex()) + "\n" for k in keys for sep in ("", " ")}))
    for name, pid in (x.split("=") for x in args.scan):
        memory = list(writable_memory(pid))
        for label, named in sessions:
            found = " ".join(f"{k}={sum(m.count(v) for m in memory)}" for k, v in named.items())
            print(f"memory {name} {label}: {found}")
    print("照合:", "一致" if good and keys else "不一致")
    return 0 if good and keys else 1


sys.exit(main())
