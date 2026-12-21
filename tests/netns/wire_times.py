#!/usr/bin/env python3
"""Switch の捕捉から、試行ごとの回線上のイベント時刻と区間を CSV にする。

  wire_times.py connect TRIALS.csv --lan-a P --lan-b P --radius P --switch-log F --out CSV
      cycle.py の CSV の各試行について、E01〜E11（性能試験計画書 3.1）と、切断の D_LOGOFF・D_LEAK を出す
  wire_times.py rekey REKEY.csv --lan-a P --lan-b P --out CSV
      rekey.py の CSV の各試行について、更新したリンク（CSV の side）での新しい SAK の配布（K_DIST）と、
      端末→Switch（up）・Switch→端末（down）の新しい AN の最初のフレーム（K_SWITCH）、切り替えの
      前後 1 秒の MACsec フレームの最大間隔（K_GAP）を出す

MACsec は Switch で終端するので、SAK の配布と AN はリンクごとに独立している。Switch→端末のフレームの
送信元 MAC は元の送信者（相手の端末）で、端末→Switch のフレームとは送信元 MAC で区別できる。

捕捉はどれも rd-sw の中で取る（lan-a・lan-b は両方向、RADIUS は ctl-sw）。鍵の値は出さない。
"""
import argparse
import csv
import datetime
import re
import struct

from mka_pcap import frames, mkpdus

A, B = "02:00:00:00:00:0a", "02:00:00:00:00:0b"


def epoch(text):
    return datetime.datetime.fromisoformat(text).replace(tzinfo=datetime.timezone.utc).timestamp()


def load(path):
    return [(when, frame[6:12].hex(":"), frame) for when, frame in frames(path)]


def first(items, start, stop):
    return next((when for when in items if start <= when <= stop), None)


def radius_packets(path):
    """(時刻, 種別, 識別子, 要求の Calling-Station-Id が A か) を返す。IPv4・UDP 1812 だけ。"""
    for when, _, frame in load(path):
        if frame[12:14] == b"\x08\x00" and frame[23] == 17:
            udp = 14 + (frame[14] & 0x0F) * 4
            payload = frame[udp + 8:]
            source, target = struct.unpack("!HH", frame[udp:udp + 4])
            if 1812 in (source, target) and len(payload) >= 20:
                port = target if source == 1812 else source
                yield when, payload[0], (port, payload[1]), b"02-00-00-00-00-0A" in payload


def connect_rows(args):
    lan_a, lan_b = load(args.lan_a), load(args.lan_b)
    radius = list(radius_packets(args.radius))
    with open(args.switch_log, encoding="utf-8") as f:
        log = [(epoch(m.group(1)), m.group(2)) for m in
               re.finditer(r"^(\S+T[\d:.]+) (.*)$", f.read(), re.M)]
    opened = [t for t, text in log if "段階=ポート認可 対象=lan-a" in text and " 結果=認可" in text]
    closed = [t for t, text in log if "段階=ポート認可 対象=lan-a" in text and " 結果=解除" in text]
    allowed = [t for t, text in log
               if re.search(r"段階=データ転送 対象=lan-a.* 結果=許可(?!でき)", text)]
    eapol_a = [(t, frame) for t, src, frame in lan_a if src == A and frame[12:14] == b"\x88\x8e"]
    distributed = sorted(item[0] for item in mkpdus(args.lan_a) if item[4] is not None)
    with open(args.trials, encoding="utf-8") as f:
        trials = list(csv.DictReader(f))
    for index, trial in enumerate(trials):
        start = epoch(trial["T_OP"])
        stop = epoch(trials[index + 1]["T_OP"]) if index + 1 < len(trials) else start + 120
        if trial["DISC_DONE"]:                # 次の試行や後の操作を含めない
            stop = min(stop, epoch(trial["DISC_DONE"]) + 2)
        mine = [p for p in radius if start <= p[0] <= stop]
        requests = {ident: t for t, code, ident, is_a in reversed(mine) if code == 1 and is_a}
        answers = [(t, code, t - requests[ident]) for t, code, ident, _ in mine
                   if code != 1 and ident in requests]
        accept = next(((t, wait) for t, code, wait in answers if code == 2), (None, None))
        time_of = {
            "E01": first([t for t, frame in eapol_a if frame[15] == 1], start, stop),
            "E02": min(requests.values(), default=None),
            "E03": accept[0],
            "E04": first(opened, start, stop),
            "E05w": first([t for t, src, frame in lan_a if src != A and frame[12:14] == b"\x88\x8e"
                           and frame[15] == 0 and frame[18] == 3], start, stop),
            "E07": first([t for t, frame in eapol_a if frame[15] == 5], start, stop),
            "E08": first(distributed, start, stop),
            "E09s": first(allowed, start, stop),
        }
        # 前の接続のフレームを拾わないよう、MACsec は SAK の配布の後だけを見る。
        for name, capture, sender in (("E10", lan_a, A), ("E11", lan_b, A)):
            time_of[name] = time_of["E08"] and first(
                [t for t, src, frame in capture
                 if src == sender and frame[12:14] == b"\x88\xe5"], time_of["E08"], stop)
        logoff = first([t for t, frame in eapol_a if frame[15] == 2], start, stop)
        row = {"trial": trial["trial"], "attempt": trial["attempt"], "result": trial["result"],
               "radius_round_trips": len(answers),
               "S_RAD_ms": sum(wait for _, _, wait in answers) * 1000 if answers else None,
               "S_RAD_LAST_ms": accept[1] * 1000 if accept[1] else None}
        for name, begin, end in (("S_AUTH_W_ms", "E01", "E05w"), ("S_AUTHZ_ms", "E03", "E04"),
                                 ("S_SAKD_ms", "E07", "E08"), ("S_FWD_ms", "E08", "E09s"),
                                 ("S_SA_ms", "E08", "E10"), ("S_RELAY_ms", "E10", "E11")):
            row[name] = span(time_of[begin], time_of[end])
        if logoff:
            row["D_LOGOFF_ms"] = span(logoff, first(closed, logoff, stop))
            # Logoff の後に、ポート B から出た A のフレームが残っていたか（0 以下なら残留なし）。
            # 再接続では、再び認可されるまでを見る。
            reopened = first(opened, logoff, stop) or stop
            leak = [t for t, src, _ in lan_b if src == A and start <= t <= reopened]
            row["D_LEAK_ms"] = span(logoff, max(leak)) if leak else None
        row.update({name: clock(when) for name, when in time_of.items()})
        yield row


def rekey_rows(args):
    macsec, distributed = {}, {}
    for name, path in (("a", args.lan_a), ("b", args.lan_b)):
        mac = A if name == "a" else B
        sent = [(t, src == mac, frame[14] & 3) for t, src, frame in load(path)
                if frame[12:14] == b"\x88\xe5"]
        macsec[name] = {"up": [(t, an) for t, from_terminal, an in sent if from_terminal],
                        "down": [(t, an) for t, from_terminal, an in sent if not from_terminal]}
        distributed[name] = sorted(t for t, _, _, _, kn in mkpdus(path) if kn is not None)
    with open(args.trials, encoding="utf-8") as f:
        trials = list(csv.DictReader(f))
    for trial in trials:
        start = epoch(trial["t_op"])
        dist = first(distributed[trial["side"]], start, start + 60)
        row = {"trial": trial["trial"], "side": trial["side"], "result": trial["result"],
               "K_DIST_ms": span(start, dist)}
        for name, sent in macsec[trial["side"]].items():
            before = [an for t, an in sent if t < start]
            switch = next((t for t, an in sent if before and t >= start and an != before[-1]), None)
            row[f"K_SWITCH_{name}_ms"] = span(dist, switch)
            near = [t for t, _ in sent if switch and abs(t - switch) <= 1]
            row[f"K_GAP_{name}_ms"] = \
                max((y - x for x, y in zip(near, near[1:])), default=None) if near else None
            if row[f"K_GAP_{name}_ms"] is not None:
                row[f"K_GAP_{name}_ms"] *= 1000
        yield row


def span(start, stop):
    return None if start is None or stop is None else (stop - start) * 1000


def clock(when):
    if when is None:
        return None
    return datetime.datetime.fromtimestamp(when, datetime.timezone.utc).strftime(
        "%Y-%m-%dT%H:%M:%S.%f")


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("mode", choices=["connect", "rekey"])
    parser.add_argument("trials")
    parser.add_argument("--lan-a", required=True)
    parser.add_argument("--lan-b", required=True)
    parser.add_argument("--radius")
    parser.add_argument("--switch-log")
    parser.add_argument("--out", required=True)
    args = parser.parse_args()
    rows = list(connect_rows(args) if args.mode == "connect" else rekey_rows(args))
    fields = list(dict.fromkeys(name for row in rows for name in row))
    with open(args.out, "w", encoding="utf-8", newline="") as f:
        writer = csv.DictWriter(f, fields)
        writer.writeheader()
        for row in rows:
            writer.writerow({name: f"{value:.3f}" if isinstance(value, float) else value
                             for name, value in row.items()})
    print(f"{args.out}: {len(rows)} 試行")


if __name__ == "__main__":
    main()
