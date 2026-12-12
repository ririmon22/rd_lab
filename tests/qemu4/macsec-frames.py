#!/usr/bin/env python3
"""T08〜T10 の MACsec フレームの解析・改変・再送（標準ライブラリだけ）。

  list PCAP [MARKER]        MACsec（0x88E5）フレームごとに 番号、時刻（UTC）、送信元、TCI の E/C、AN、PN、長さ、SHA-256 先頭
  an PCAP SRC               SRC からの MACsec フレームの AN ごとの件数、最初と最後の時刻、PN の範囲
  diff PCAP1 PCAP2 SRC      SRC からの同じ PN のフレームを 2 つの捕捉で比べ、違うバイトの位置を出す
  trace FILE                sa-trace（`ip macsec show` の時刻付き連続記録）から、TX の使用中 AN と
                            SA（AN、鍵識別子 KI = MI 12 バイト＋KN 4 バイトの先頭 4 バイトと末尾 4 バイト、状態）
                            の変化だけを時刻付きで出す（PN は変化の時点の値。KI は鍵ではない）
  pingstat FILE             `ping -D` の出力から送信数、受信数、欠落した icmp_seq、受信の最大間隔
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


def frames(path, ts=False):
    d = open(path, 'rb').read()
    if len(d) < 24:
        return
    e = '<' if d[:4] in (b'\xd4\xc3\xb2\xa1', b'\x4d\x3c\xb2\xa1') else '>'
    div = 1e9 if d[:4] in (b'\x4d\x3c\xb2\xa1', b'\xa1\xb2\x3c\x4d') else 1e6
    off = 24
    while off + 16 <= len(d):
        sec, frac, incl, _ = struct.unpack(e + 'IIII', d[off:off + 16])
        off += 16
        yield (sec + frac / div, d[off:off + incl]) if ts else d[off:off + incl]
        off += incl


def macsec(path, ts=False):
    return [x for x in frames(path, ts) if len(x[1] if ts else x) >= 20 and (x[1] if ts else x)[12:14] == b'\x88\xe5']


def utc(t):
    return time.strftime('%H:%M:%S', time.gmtime(t)) + ('%.3f' % (t % 1))[1:]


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
        for i, (tm, f) in enumerate(macsec(a[1], True), 1):
            t = sectag(f)
            extra = ' marker=%d' % (mk in f) if mk else ''
            print('%d %s src=%s E=%d C=%d AN=%d PN=%d len=%d sha=%s%s'
                  % (i, utc(tm), f[6:12].hex(':'), t['E'], t['C'], t['AN'], t['PN'], len(f), short(f), extra))
    elif cmd == 'an':
        src = bytes.fromhex(a[2].replace(':', ''))
        by = {}
        for tm, f in macsec(a[1], True):
            if f[6:12] != src:
                continue
            t = sectag(f)
            x = by.setdefault(t['AN'], [0, tm, tm, t['PN'], t['PN']])
            x[0] += 1; x[2] = tm; x[3] = min(x[3], t['PN']); x[4] = max(x[4], t['PN'])
        for an, (n, t0, t1, p0, p1) in sorted(by.items(), key=lambda kv: kv[1][1]):
            print('AN=%d 件数=%d 最初=%s 最後=%s PN=%d〜%d' % (an, n, utc(t0), utc(t1), p0, p1))
    elif cmd == 'diff':
        src = bytes.fromhex(a[3].replace(':', ''))
        def bypn(p):
            return {sectag(f)['PN']: f for f in macsec(p) if f[6:12] == src}
        x, y = bypn(a[1]), bypn(a[2])
        for pn in sorted(set(x) & set(y)):
            d = [i for i in range(min(len(x[pn]), len(y[pn]))) if x[pn][i] != y[pn][i]]
            print('PN=%d len=%d/%d 違うバイト=%s sha=%s/%s' % (pn, len(x[pn]), len(y[pn]), d or 'なし', short(x[pn]), short(y[pn])))
    elif cmd == 'trace':
        prev = None
        cur = None
        def emit(t, st):
            nonlocal prev
            key = (st['tx_on'], tuple(sorted((k[0], k[1], v[1], v[2]) for k, v in st['sa'].items())))
            if key != prev:
                sas = ' '.join('%s%d(KI=%s…%s %s PN=%d)' % (k[0], k[1], v[2][:8], v[2][-8:], v[1], v[0]) for k, v in sorted(st['sa'].items()))
                print('%s TX使用中=AN%s %s' % (t, st['tx_on'], sas))
                prev = key
        sec = None
        for ln in open(a[1]):
            s2 = ln.strip()
            if s2.startswith('@'):
                if cur:
                    emit(cur['t'], cur)
                cur = {'t': s2.split()[1][:12], 'tx_on': '-', 'sa': {}}
            elif cur is None:
                continue
            elif s2.startswith('TXSC:'):
                sec = 'TX'
                cur['tx_on'] = s2.split()[-1]
            elif s2.startswith('RXSC:'):
                sec = 'RX'
            elif s2.split(':')[0].isdigit() and ': PN' in s2:
                an = int(s2.split(':')[0])
                pn = int(s2.split('PN ')[1].split(',')[0])
                state = s2.split('state ')[1].split(',')[0]
                key = s2.split('key ')[1].strip() if 'key ' in s2 else ''
                cur['sa'][(sec, an)] = (pn, state, key)
        if cur:
            emit(cur['t'], cur)
    elif cmd == 'pingstat':
        import re
        got = {}
        sent = None
        for ln in open(a[1]):
            m = re.match(r'\[(\d+\.\d+)\].*icmp_seq=(\d+)', ln)
            if m and 'bytes from' in ln:
                got[int(m.group(2))] = float(m.group(1))
            m = re.match(r'(\d+) packets transmitted', ln)
            if m:
                sent = int(m.group(1))
        seqs = sorted(got)
        miss = [q for q in range(1, (sent or (seqs[-1] if seqs else 0)) + 1) if q not in got]
        ts = sorted(got.values())
        gaps = [(ts[i + 1] - ts[i], ts[i]) for i in range(len(ts) - 1)]
        g, at = max(gaps) if gaps else (0, 0)
        print('送信=%s 受信=%d 欠落=%d 欠落seq=%s 受信の最大間隔=%.3f 秒（%s の後）'
              % (sent, len(got), len(miss), (miss[:20] or 'なし'), g, utc(at) if at else '-'))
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
