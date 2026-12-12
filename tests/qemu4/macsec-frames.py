#!/usr/bin/env python3
"""T08〜T10 の MACsec フレームの解析・改変・再送（標準ライブラリだけ）。

  list PCAP [MARKER]        MACsec（0x88E5）フレームごとに 番号、送信元、TCI の E/C、AN、PN、長さ、SHA-256 先頭
  tci PCAP [MARKER]         TCI（E・C・SC・AN）と送信元ごとの件数、マーカーが平文で読めるフレーム数
  hex PCAP N                N 番目（list の番号）のフレームを 16 進で出す
  mutate HEX payload|icv    暗号化された本体の中央、または ICV の最後の 1 バイトを反転した 16 進を出す
                            （PN と SecTAG は変えない）。標準エラーに反転した位置を出す
  find PCAP HEX             PCAP の中で HEX とバイト単位で一致するフレームの件数
  stats FILE                `ip -s macsec show` の出力から RXSC・RXSA の受信統計を key=value で出す
  send IFACE [GAP]          標準入力の 16 進フレームを 1 行ずつ AF_PACKET で IFACE に送る（root）

鍵は扱わない。フレームは暗号化されたまま扱い、復号しない。
"""
import hashlib
import struct
import sys
import time

ICV_LEN = 16


def frames(path):
    d = open(path, 'rb').read()
    if len(d) < 24:
        return
    e = '<' if d[:4] in (b'\xd4\xc3\xb2\xa1', b'\x4d\x3c\xb2\xa1') else '>'
    off = 24
    while off + 16 <= len(d):
        _, _, incl, _ = struct.unpack(e + 'IIII', d[off:off + 16])
        off += 16
        yield d[off:off + incl]
        off += incl


def macsec(path):
    return [f for f in frames(path) if len(f) >= 20 and f[12:14] == b'\x88\xe5']


def sectag(f):
    tci = f[14]
    sc = (tci >> 5) & 1
    pn = struct.unpack('>I', f[16:20])[0]
    hdr = 28 if sc else 20
    return {'E': (tci >> 3) & 1, 'C': (tci >> 2) & 1, 'SC': sc, 'AN': tci & 3,
            'PN': pn, 'SCI': f[20:28].hex() if sc else '-', 'hdr': hdr}


def short(f):
    return hashlib.sha256(f).hexdigest()[:12]


def main(a):
    cmd = a[0]
    if cmd == 'list':
        mk = a[2].encode() if len(a) > 2 else None
        for i, f in enumerate(macsec(a[1]), 1):
            t = sectag(f)
            extra = ' marker=%d' % (mk in f) if mk else ''
            print('%d src=%s E=%d C=%d AN=%d PN=%d len=%d sha=%s%s'
                  % (i, f[6:12].hex(':'), t['E'], t['C'], t['AN'], t['PN'], len(f), short(f), extra))
    elif cmd == 'tci':
        import collections
        mk = a[2].encode() if len(a) > 2 else b'RDLAB'
        c = collections.Counter()
        n = m = 0
        for f in macsec(a[1]):
            t = sectag(f)
            n += 1
            m += mk in f
            c['E=%d C=%d SC=%d AN=%d src=%s' % (t['E'], t['C'], t['SC'], t['AN'], f[6:12].hex(':'))] += 1
        print('macsec_frames=%d marker_%s=%d' % (n, mk.decode(), m))
        for k, v in sorted(c.items()):
            print('  %s: %d' % (k, v))
    elif cmd == 'hex':
        print(macsec(a[1])[int(a[2]) - 1].hex())
    elif cmd == 'mutate':
        f = bytearray(bytes.fromhex(a[1]))
        t = sectag(f)
        if a[2] == 'payload':
            pos = (t['hdr'] + len(f) - ICV_LEN) // 2
            what = '暗号化された本体'
        else:
            pos = len(f) - 1
            what = 'ICV'
        f[pos] ^= 0xFF
        print(f.hex())
        print('反転: %s のオフセット %d（PN=%d は変えない）' % (what, pos, t['PN']), file=sys.stderr)
    elif cmd == 'find':
        h = bytes.fromhex(a[2])
        print(sum(1 for f in macsec(a[1]) if f == h))
    elif cmd == 'stats':
        # 区切り: SecY（先頭）→ TXSC → TXSA（"N: PN"）→ RXSC → RXSA。受信側（secy、rxsc、rxsa）だけ出す
        lines = open(a[1]).read().splitlines()
        out = []
        sc = where = 'secy'
        for i, ln in enumerate(lines):
            s = ln.strip()
            if s.startswith('TXSC:'):
                sc = where = 'txsc'
            elif s.startswith('RXSC:'):
                sc = where = 'rxsc'
            elif s.split(':')[0].isdigit() and ': PN' in s:
                where = sc[:2] + 'sa' + s.split(':')[0]
            elif s.startswith('stats:') and i + 1 < len(lines):
                keys, vals = s.split()[1:], lines[i + 1].split()
                w = 'secy' if 'InPktsNoTag' in keys else where   # SecY の統計は TXSC の行の直後に出る
                if len(keys) == len(vals) and not w.startswith('tx'):
                    out += ['%s.%s=%s' % (w, k, v) for k, v in zip(keys, vals) if k.startswith('In')]
        print(' '.join(out))
    elif cmd == 'send':
        import socket
        s = socket.socket(socket.AF_PACKET, socket.SOCK_RAW)
        s.bind((a[1], 0))
        gap = float(a[2]) if len(a) > 2 else 0.5
        for ln in sys.stdin:
            ln = ln.strip()
            if not ln:
                continue
            f = bytes.fromhex(ln)
            s.send(f)
            t = sectag(f)
            print('%s sent %s PN=%d len=%d sha=%s' % (time.strftime('%H:%M:%S', time.gmtime()), a[1], t['PN'], len(f), short(f)))
            time.sleep(gap)
    else:
        sys.exit(__doc__)


if __name__ == '__main__':
    main(sys.argv[1:] or ['help'])
