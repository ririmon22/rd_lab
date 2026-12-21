#!/usr/bin/env python3
"""障害の発生・解除の時刻と、観測の記録から、検知・遮断・復旧の時間を別々に計算する。

  fault_times.py WATCH.csv MARKS.txt [--ping FILE ...] [--out FILE.csv]

WATCH.csv  state_watch.py --csv の出力
MARKS.txt  1 行に `epoch 種別`。種別は fault（障害を起こした）か clear（障害を取り除いた）。
           `echo "$(date +%s.%3N) fault" >> marks.txt` で残す。fault から次の fault の前までが 1 試行
--ping     `ping -D` の出力。`名前=ファイル` の形で複数指定できる（例: ab=ping-ab.txt）

試行ごとに、起点（発生・解除）から各項目が最初に変わるまでの秒数を出す。変わらなければ「変化なし」で、
検知しなかったことを表す（失敗ではない）。計算だけで、判定はしない。
  発生から: 端末の state が sa-ready でなくなる、端末と Switch の SA が消える、転送が
            止まる（forward_ports から消える）、最後の ping の応答
  解除から: 再認証（decisions.log の増加）、転送が許可される、sa-ready、SA の復活、最初の ping の応答
分解能は state_watch.py の間隔（既定 0.2 秒）と ping の間隔に限られる。
"""
import argparse
import csv
import re

# (列名, 機器, 項目, 変わった後の値の条件)
LOSSES = [
    ("A_link断", "A", "link", lambda v: "/carrier/" not in v),
    ("B_link断", "B", "link", lambda v: "/carrier/" not in v),
    ("A_state離脱", "A", "state", lambda v: v != "sa-ready"),
    ("B_state離脱", "B", "state", lambda v: v != "sa-ready"),
    ("A_SA消失", "A", "sa", lambda v: v == "なし"),
    ("B_SA消失", "B", "sa", lambda v: v == "なし"),
    ("SwitchのA側SA消失", "switch", "sa_a", lambda v: v == "なし"),
    ("SwitchのB側SA消失", "switch", "sa_b", lambda v: v == "なし"),
    ("転送A停止", "switch", "forward_ports", lambda v: "macsec-a" not in v),
    ("転送B停止", "switch", "forward_ports", lambda v: "macsec-b" not in v),
]
RETURNS = [
    ("RADIUS判定", "radius", "decisions", lambda v: True),
    ("転送A許可", "switch", "forward_ports", lambda v: "macsec-a" in v),
    ("転送B許可", "switch", "forward_ports", lambda v: "macsec-b" in v),
    ("A_sa-ready", "A", "state", lambda v: v == "sa-ready"),
    ("B_sa-ready", "B", "state", lambda v: v == "sa-ready"),
    ("A_SA復活", "A", "sa", lambda v: "TX" in v and "RX" in v),
    ("B_SA復活", "B", "sa", lambda v: "TX" in v and "RX" in v),
]


def first_change(rows, start, stop, device, item, matches):
    """(start, stop] で、条件を満たさない値から満たす値へ変わった最初の時刻を返す。なければ None。

    decisions は行数なので、変わったこと自体を条件とする。
    """
    for when, row_device, row_item, old, value in rows:
        if start < when <= stop and old and (row_device, row_item) == (device, item) \
                and matches(value) and (item == "decisions" or not matches(old)):
            return when
    return None


def replies(path):
    with open(path, encoding="utf-8") as f:
        return [float(t) for t in re.findall(r"^\[(\d+\.\d+)\] \d+ bytes from", f.read(), re.M)]


def seconds(start, when):
    return "変化なし" if when is None else f"{when - start:.1f}"


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("watch")
    parser.add_argument("marks")
    parser.add_argument("--ping", action="append", default=[])
    parser.add_argument("--out")
    args = parser.parse_args()
    with open(args.watch, encoding="utf-8") as f:
        rows = [(float(r["epoch"]), r["device"], r["item"], r["old"], r["new"])
                for r in csv.DictReader(f)]
    with open(args.marks, encoding="utf-8") as f:
        marks = [(float(line.split()[0]), line.split()[1]) for line in f if line.strip()]
    pings = {name: replies(path) for name, path in (p.split("=", 1) for p in args.ping)}
    faults = [when for when, kind in marks if kind == "fault"]
    results = []
    for trial, fault in enumerate(faults, 1):
        stop = faults[trial] if trial < len(faults) else float("inf")
        clear = next((when for when, kind in marks if kind == "clear" and fault < when < stop), None)
        result = {"trial": trial}
        for name, device, item, matches in LOSSES:
            result["発生→" + name] = seconds(fault, first_change(rows, fault, clear or stop,
                                                                device, item, matches))
        if clear:
            result["障害の長さ"] = f"{clear - fault:.1f}"
            for name, device, item, matches in RETURNS:
                result["解除→" + name] = seconds(clear, first_change(rows, clear, stop,
                                                                    device, item, matches))
        for name, times in pings.items():
            until = clear or stop
            during = [t for t in times if fault < t <= until]
            result[f"発生→{name}最後の応答"] = seconds(fault, during[-1]) if during else "0.0"
            if clear:
                result[f"解除→{name}最初の応答"] = \
                    seconds(clear, next((t for t in times if clear < t < stop), None))
            near = [t for t in times if fault - 1 <= t < stop]
            result[f"{name}応答の最大間隔"] = \
                f"{max((b - a for a, b in zip(near, near[1:])), default=0):.1f}"
        results.append(result)
        print(f"試行 {trial}（秒）")
        for name, value in list(result.items())[1:]:
            print(f"  {name}: {value}")
    if args.out and results:
        with open(args.out, "w", encoding="utf-8", newline="") as f:
            writer = csv.DictWriter(f, list(dict.fromkeys(k for r in results for k in r)))
            writer.writeheader()
            writer.writerows(results)


if __name__ == "__main__":
    main()
