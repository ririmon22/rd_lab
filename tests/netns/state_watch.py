#!/usr/bin/env python3
"""端末 A・B、Switch、RADIUS の状態を一定間隔で読み、変わった項目だけを時刻付きで出す。

  state_watch.py SECONDS [--interval 0.2] [--csv FILE] [--counters FILE]

名前空間の外（root の普通のシェル）で動かす。読み取りだけで、どの機器の状態も変えない。判定もしない。
標準出力: `時刻(UTC) 機器 項目: 前の値 -> 今の値`。最初の 1 回は全項目の値を出す。
--csv:      標準出力と同じ変化の記録。列は epoch,utc,device,item,old,new（fault_times.py が読む）
--counters: 毎回の値。列は epoch,utc,name,value（PN と、Switch のポート別カウンタ）

項目（括弧内は、値を読む元）:
  端末    link（access0 の carrier と operstate）、process（プロセスの有無）、state（端末ログの最後の
          state: の行）、macsec0（IF の有無と operstate）、tx_an（使用中の送信 AN）、sa（SA の一覧と鍵識別子）
  switch  link_a・link_b・link_radius、process、forward_ports（nftables の set。転送を許した MACsec
          仮想 NIC）、tx_an_a・tx_an_b と sa_a・sa_b（macsec-a・macsec-b の送信 AN と SA）
  radius  link、process、decisions（decisions.log の行数）
state は rd-supplicant 自身の認識、macsec0・sa はカーネルの実体。食い違うことがあるので別に出す。
process の T は停止中（SIGSTOP）、- はプロセスなし。分解能は間隔と ip コマンドの実行時間に限られる。
"""
import argparse
import csv
import glob
import os
import re
import subprocess
import time

from sa_watch import read_sas

ROOT = os.environ.get("RD_LAB_ROOT")
LOG_DIR = os.path.join(ROOT, "logs") if ROOT else "/var/log/rd_lab"
DECISIONS = os.path.join(ROOT, "run/radius/decisions.log") if ROOT else "/run/rd_lab/radius/decisions.log"
TERMINALS = {"A": "rd-a", "B": "rd-b"}


def run(namespace, *command):
    result = subprocess.run(["ip", "netns", "exec", namespace, *command],
                            capture_output=True, text=True, check=False)
    return result.stdout


def links(namespace):
    """{IF 名: "carrier/operstate"} を返す。carrier は物理層（veth では相手側の up）の有無。"""
    table = {}
    for line in run(namespace, "ip", "-o", "link", "show").splitlines():
        match = re.match(r"\d+: ([^:@]+)\S* <([^>]*)>.* state (\S+)", line)
        if match:
            name, flags, state = match.groups()
            flags = flags.split(",")
            admin = "up" if "UP" in flags else "admin-down"
            carrier = "carrier" if "LOWER_UP" in flags else "no-carrier"
            table[name] = f"{admin}/{carrier}/{state}"
    return table


def processes():
    """{名前空間で動く rd-* の役割: 状態の文字} を返す（S・R は動作中、T は停止中、- はなし）。"""
    found = {"A": "-", "B": "-", "switch": "-", "radius": "-"}
    for path in glob.glob("/proc/[0-9]*"):
        try:
            with open(path + "/cmdline", "rb") as f:
                command = f.read().split(b"\0")
            with open(path + "/stat", encoding="ascii", errors="replace") as f:
                state = f.read().rsplit(")", 1)[1].split()[0]
        except (OSError, IndexError):
            continue
        program = os.path.basename(command[0].decode(errors="replace"))
        role = {"rd-switch": "switch", "rd-radius": "radius"}.get(program)
        if program == "rd-supplicant":
            role = "B" if b"terminal-b" in command[1] else "A"
        if role:
            found[role] = "T" if state == "T" else "run"
    return found


def supplicant_state(terminal):
    """端末ログの最後の state: の行から、rd-supplicant が認識している状態を返す。"""
    logs = glob.glob(f"{LOG_DIR}/supplicant-{terminal}-2*.log")
    if not logs:
        return "-"
    with open(max(logs, key=os.path.getmtime), "rb") as f:
        f.seek(max(0, os.path.getsize(f.name) - 65536))
        text = f.read().decode(errors="replace")
    states = re.findall(r"state: \S+ -> (\S+)", text)
    return states[-1] if states else "disconnected"


def line_count(path):
    try:
        with open(path, "rb") as f:
            return str(f.read().count(b"\n"))
    except OSError:
        return "-"


def format_sas(sas):
    """SA の一覧を、比較しやすい 1 行の文字列にする。"""
    return " ".join(f"{direction}{an}:{state}:{ki}"
                    for (direction, an), (_, state, ki) in sorted(sas.items())) or "なし"


def sample():
    """({(機器, 項目): 値}, {カウンタ名: 値}) を返す。"""
    items, counters, alive = {}, {}, processes()
    for terminal, namespace in TERMINALS.items():
        table = links(namespace)
        tx_an, sas = read_sas("macsec0", ["ip", "netns", "exec", namespace])
        items[(terminal, "link")] = table.get("access0", "-")
        items[(terminal, "process")] = alive[terminal]
        items[(terminal, "state")] = supplicant_state(terminal) if alive[terminal] != "-" else "-"
        items[(terminal, "macsec0")] = table.get("macsec0", "なし")
        items[(terminal, "tx_an")] = tx_an or "-"
        items[(terminal, "sa")] = format_sas(sas)
        for (direction, an), (pn, _, _) in sas.items():
            counters[f"{terminal}_{direction}{an}_PN"] = pn
    table = links("rd-sw")
    items[("switch", "link_a")] = table.get("lan-a", "-")
    items[("switch", "link_b")] = table.get("lan-b", "-")
    items[("switch", "link_radius")] = table.get("ctl-sw", "-")
    items[("switch", "process")] = alive["switch"]
    for link in "ab":
        tx_an, sas = read_sas(f"macsec-{link}", ["ip", "netns", "exec", "rd-sw"])
        items[("switch", f"tx_an_{link}")] = tx_an or "-"
        items[("switch", f"sa_{link}")] = format_sas(sas)
        for (direction, an), (pn, _, _) in sas.items():
            counters[f"switch_{link}_{direction}{an}_PN"] = pn
    # 物理 NIC の入口のカウンタは netdev、転送のカウンタと集合は bridge のテーブルにある。
    ruleset = "".join(run("rd-sw", "nft", "list", "table", family, "rd_lab")
                      for family in ("netdev", "bridge"))
    ports = re.search(r"set forward_ports \{.*?\n\t\}", ruleset, re.S)
    elements = re.search(r"elements = \{(.*?)\}", ports.group(), re.S) if ports else None
    items[("switch", "forward_ports")] = \
        " ".join(sorted(re.findall(r'"([^"]+)"', elements.group(1)))) if elements else "なし"
    for name, packets in re.findall(r"counter (\w+) \{\s*packets (\d+)", ruleset):
        counters[name] = int(packets)
    items[("radius", "link")] = links("rd-r").get("ctl-r", "-")
    items[("radius", "process")] = alive["radius"]
    items[("radius", "decisions")] = line_count(DECISIONS)
    return items, counters


def utc(now):
    return time.strftime("%H:%M:%S", time.gmtime(now)) + ".%03d" % int(now % 1 * 1000)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("seconds", type=float)
    parser.add_argument("--interval", type=float, default=0.2)
    parser.add_argument("--csv")
    parser.add_argument("--counters")
    args = parser.parse_args()
    changes = open(args.csv, "w", encoding="utf-8", newline="") if args.csv else None
    values = open(args.counters, "w", encoding="utf-8", newline="") if args.counters else None
    if changes:
        csv.writer(changes).writerow(["epoch", "utc", "device", "item", "old", "new"])
    if values:
        csv.writer(values).writerow(["epoch", "utc", "name", "value"])
    previous, samples, longest, end = {}, 0, 0.0, time.monotonic() + args.seconds
    while time.monotonic() < end:
        now, begin = time.time(), time.monotonic()
        items, counters = sample()
        samples += 1
        for (device, item), value in items.items():
            old = previous.get((device, item), "")
            if value != old:
                print(f"{utc(now)} {device:6} {item}: {old or '(開始)'} -> {value}", flush=True)
                if changes:
                    csv.writer(changes).writerow([f"{now:.3f}", utc(now), device, item, old, value])
                    changes.flush()
        if values:
            csv.writer(values).writerows([f"{now:.3f}", utc(now), name, value]
                                         for name, value in sorted(counters.items()))
        previous = items
        longest = max(longest, time.monotonic() - begin)
        time.sleep(max(0.0, args.interval - (time.monotonic() - begin)))
    print(f"観測 {samples} 回（平均間隔 {args.seconds / max(samples, 1):.3f} 秒、"
          f"1 回の読み取りの最大 {longest:.3f} 秒）")


if __name__ == "__main__":
    main()

