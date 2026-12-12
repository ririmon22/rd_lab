#!/usr/bin/env python3
"""端末側の接続時間の計測（T13）。端末 A の上で root で実行する。

接続操作の直前に起動し、アクセス NIC（既定 ens4）のフレームを AF_PACKET で
見て、次の時刻を単調時計（time.monotonic_ns、rd_mono_us と同じ
CLOCK_MONOTONIC）と実時刻の組で記録する:

  start     自端末が送った最初の EAPOL-Start
  eap_ok    受信した EAP-Success（eap_fail: EAP-Failure）
  mka_tx / mka_rx  最初の MKPDU（EAPOL-MKA）の送信・受信
  macsec_tx / macsec_rx  最初の MACsec フレーム（0x88E5）の送信・受信
  echo      MACsec IF 経由の ICMP Echo に最初の応答が届いた時刻
            （最初の双方向通信の成功）

MACsec IF ができたら、対向（既定 198.18.30.12）へ 10 ms ごとに Echo を送る。
Echo の応答が届くか、期限（既定 60 秒）で終わり、1 行の JSON を出す。
フレームの中身は記録しない（EAPOL の種別と EAP の符号だけを見る）。
baseline の配布物でも同じように使える（rd-supplicant に依存しない）。
"""
import json
import os
import select
import socket
import struct
import subprocess
import sys
import time

ETH_P_ALL = 0x0003
PACKET_OUTGOING = 4


def now():
    return {"mono_us": time.monotonic_ns() // 1000, "wall": time.time()}


def macsec_ifs():
    out = subprocess.run(["ip", "-br", "link", "show", "type", "macsec"],
                         capture_output=True, text=True).stdout
    return [line.split()[0].split("@")[0] for line in out.splitlines() if line.strip()]


def csum(b):
    if len(b) % 2:
        b += b"\0"
    s = sum(struct.unpack("!%dH" % (len(b) // 2), b))
    s = (s >> 16) + (s & 0xFFFF)
    s += s >> 16
    return ~s & 0xFFFF


def main():
    ifname = sys.argv[1] if len(sys.argv) > 1 else "ens4"
    peer = sys.argv[2] if len(sys.argv) > 2 else "198.18.30.12"
    limit = float(sys.argv[3]) if len(sys.argv) > 3 else 60.0
    out = sys.argv[4] if len(sys.argv) > 4 else None
    before = set(macsec_ifs())

    raw = socket.socket(socket.AF_PACKET, socket.SOCK_RAW, socket.htons(ETH_P_ALL))
    raw.bind((ifname, 0))
    t = {"probe_start": now()}
    deadline = time.monotonic() + limit
    icmp = None
    seq = 0
    ident = os.getpid() & 0xFFFF
    last_ping = 0.0
    last_ifcheck = 0.0
    mif = None
    print("probe ready", file=sys.stderr, flush=True)

    def mark(k):
        if k not in t:
            t[k] = now()

    while time.monotonic() < deadline and "echo" not in t:
        socks = [raw] + ([icmp] if icmp else [])
        r, _, _ = select.select(socks, [], [], 0.005)
        for s in r:
            if s is raw:
                data, addr = raw.recvfrom(2048)
                out_dir = addr[2] == PACKET_OUTGOING
                if len(data) < 14:
                    continue
                et = struct.unpack("!H", data[12:14])[0]
                if et == 0x888E and len(data) >= 16:
                    ptype = data[15]
                    if ptype == 1 and out_dir:
                        mark("start")
                    elif ptype == 0 and not out_dir and len(data) >= 19:
                        code = data[18]
                        if code == 3:
                            mark("eap_ok")
                        elif code == 4:
                            mark("eap_fail")
                    elif ptype == 5:
                        mark("mka_tx" if out_dir else "mka_rx")
                elif et == 0x88E5:
                    mark("macsec_tx" if out_dir else "macsec_rx")
            else:
                data = icmp.recv(2048)
                ihl = (data[0] & 0x0F) * 4
                if len(data) >= ihl + 8 and data[ihl] == 0:
                    rid, _ = struct.unpack("!HH", data[ihl + 4:ihl + 8])
                    if rid == ident:
                        mark("echo")
        m = time.monotonic()
        if mif is None and "eap_ok" in t and m - last_ifcheck > 0.02:
            last_ifcheck = m
            new = [i for i in macsec_ifs() if i not in before]
            if new:
                mif = new[0]
                mark("macsec_if")
                icmp = socket.socket(socket.AF_INET, socket.SOCK_RAW, socket.IPPROTO_ICMP)
                icmp.setsockopt(socket.SOL_SOCKET, socket.SO_BINDTODEVICE, mif.encode())
        if icmp and m - last_ping >= 0.01:
            last_ping = m
            seq = (seq + 1) & 0xFFFF
            hdr = struct.pack("!BBHHH", 8, 0, 0, ident, seq)
            body = b"rd_lab T13 probe"
            pkt = struct.pack("!BBHHH", 8, 0, csum(hdr + body), ident, seq) + body
            try:
                icmp.sendto(pkt, (peer, 0))
                mark("first_ping_tx")
            except OSError:
                pass  # 近隣解決前・IF 準備前は送れないことがある
    t["pings_sent"] = seq
    t["macsec_ifname"] = mif
    t["result"] = "echo" if "echo" in t else ("eap_fail" if "eap_fail" in t else "timeout")
    line = json.dumps(t, ensure_ascii=False)
    if out:
        with open(out, "w") as f:
            f.write(line + "\n")
    print(line)


if __name__ == "__main__":
    main()
