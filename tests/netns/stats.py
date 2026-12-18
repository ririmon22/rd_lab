#!/usr/bin/env python3
"""CSV の数値の列を、性能試験計画書 5 章の規則で要約する。

  stats.py CSV [列名 ...]     列名を省くと、名前が _ms で終わる列すべて

成功した行（result 列が「成功」「更新」、または result 列がない）の値だけを使い、失敗の件数を別に出す。
P95 は 20 件以上、P99 は 100 件以上のときだけ出す。中央値の 95% 信頼区間はブートストラップ
（10,000 回、乱数の種 1）。外れ値は削除しない。
"""
import csv
import random
import statistics
import sys


def percentile(values, rate):
    position = (len(values) - 1) * rate
    low = int(position)
    high = min(low + 1, len(values) - 1)
    return values[low] + (values[high] - values[low]) * (position - low)


def main():
    if len(sys.argv) < 2:
        raise SystemExit(__doc__)
    with open(sys.argv[1], encoding="utf-8") as f:
        rows = list(csv.DictReader(f))
    good = [row for row in rows if row.get("result", "成功") in ("成功", "更新")]
    print(f"行 {len(rows)} 成功 {len(good)} 失敗 {len(rows) - len(good)}")
    for name in sys.argv[2:] or [n for n in rows[0] if n.endswith("_ms")]:
        values = sorted(float(row[name]) for row in good if row[name] not in ("", None))
        if len(values) < 2:
            print(f"{name}: 値が {len(values)} 件（要約しない）")
            continue
        rng = random.Random(1)
        medians = sorted(statistics.median(rng.choices(values, k=len(values))) for _ in range(10000))
        text = (f"{name}: n={len(values)} 最小={values[0]:.3f} 中央値={statistics.median(values):.3f} "
                f"[95%CI {percentile(medians, .025):.3f}, {percentile(medians, .975):.3f}] "
                f"平均={statistics.mean(values):.3f} 最大={values[-1]:.3f} "
                f"標準偏差={statistics.stdev(values):.3f} "
                f"IQR={percentile(values, .75) - percentile(values, .25):.3f}")
        if len(values) >= 20:
            text += f" P95={percentile(values, .95):.3f}"
        if len(values) >= 100:
            text += f" P99={percentile(values, .99):.3f}"
        print(text)


if __name__ == "__main__":
    main()
