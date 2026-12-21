#!/usr/bin/env python3
"""認証時間の測定結果を、端末と RADIUS の事象ログから CSV と要約にする。

    auth_perf.py OUT_DIR ATTEMPTS     1 回の測定（tests/netns-lab.sh --group perf）を CSV にする
    auth_perf.py --summary CSV...     CSV をまとめて要約の表を出す

列（ミリ秒）:
    auth     端末が最初の EAP 要求を受けてから、EAP-Success を受けるまで
    tpm      端末の TPM の処理（Quote、PCR の読み出し、ActivateCredential）。基準構成では空
    verify   RADIUS が CHALLENGE を送ってから、判定を終えるまで（tpm を含む）。基準構成では空
各 CSV の 1 行目は、起動直後の接続（初回）で、再認証とは条件が違うので、要約では分ける。
時刻は同じホストの時計の値。成功しなかった試行は、行を残して auth を空にする。
"""
import csv
import datetime
import glob
import math
import re
import statistics
import sys


def stamp(line):
    return datetime.datetime.fromisoformat(re.search(r"\d{4}-\d\d-\d\dT[\d:.]+", line)[0])


def ms(start, end):
    return round((end - start).total_seconds() * 1000, 3)


def verifications(path):
    """RADIUS のログから、A の CHALLENGE から合格までの時間を (合格時刻, ms) で返す。"""
    started, result = None, []
    for line in open(path, encoding="utf-8"):
        if "段階=アテステーション 対象=A/" not in line:
            continue
        if "結果=開始" in line:
            started = stamp(line)
        elif "結果=成功" in line and started:
            result.append((stamp(line), ms(started, stamp(line))))
    return result


def collect(out, attempts):
    verified = verifications(f"{out}/radius.console")
    rows, started, tpm = [], None, ""
    for line in open(max(glob.glob(f"{out}/supplicant-a.console")), encoding="utf-8"):
        if "段階=EAP 対象=A" in line and "結果=開始" in line:
            if started:
                rows.append({"auth": "", "tpm": tpm, "verify": ""})
            started, tpm = stamp(line), ""
        elif "結果=応答 理由=TPM" in line:
            tpm = float(re.search(r"処理 ([\d.]+)", line)[1])
        elif re.search(r"段階=EAP-T(LS|EAP) 対象=A\S* 結果=成功", line) and started:
            end = stamp(line)
            inside = [v for t, v in verified if started <= t <= end]
            rows.append({"auth": ms(started, end), "tpm": tpm, "verify": inside[0] if inside else ""})
            started = None
    rows += [{"auth": "", "tpm": "", "verify": ""}] * (attempts - len(rows))
    with open(f"{out}/perf.csv", "w", newline="") as f:
        writer = csv.DictWriter(f, ["trial", "auth", "tpm", "verify"])
        writer.writeheader()
        writer.writerows({"trial": i + 1, **row} for i, row in enumerate(rows))


def percentile(values, p):
    """最近順位法（nearest rank）。"""
    return sorted(values)[math.ceil(p / 100 * len(values)) - 1]


def summarize(paths):
    rows = [row for path in paths for row in csv.DictReader(open(path))]
    failed = sum(not row["auth"] for row in rows)
    print(f"試行 {len(rows)}、成功 {len(rows) - failed}、失敗・欠測 {failed}")
    print("| 項目 | n | 最小 | 中央値 | 平均 | 標準偏差 | P95 | 最大 |\n| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |")
    first = [float(row["auth"]) for row in rows if row["trial"] == "1" and row["auth"]]
    rows = [row for row in rows if row["trial"] != "1"]
    for name in ("auth", "tpm", "verify"):
        v = [float(row[name]) for row in rows if row[name]]
        if len(v) > 1:
            print(f"| {name} | {len(v)} | {min(v):.1f} | {statistics.median(v):.1f} | {statistics.mean(v):.1f} | "
                  f"{statistics.stdev(v):.1f} | {percentile(v, 95):.1f} | {max(v):.1f} |")
    print(f"初回の auth（上の表に含めない）: {', '.join(f'{x:.1f}' for x in first)}")


if __name__ == "__main__":
    if sys.argv[1] == "--summary":
        summarize(sys.argv[2:])
    else:
        collect(sys.argv[1], int(sys.argv[2]))
