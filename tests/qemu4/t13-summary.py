#!/usr/bin/env python3
"""T13 の集計。t13.sh が出した JSONL（1 行 1 試行）から区間ごとの試行数・中央値・最大値・最小値を出す。

  python3 -I t13-summary.py T13-att.jsonl            # 1 構成の表
  python3 -I t13-summary.py T13-att.jsonl T13-base.jsonl   # 比較の表（前者 − 後者）

区間の値はすべて同じノードの単調時計の差（ms）。ダミーの時間は実 TPM の処理時間ではない。
"""
import json
import re
import statistics
import sys

KV = re.compile(r"([^\s=：:]+)=(-?[0-9]+(?:\.[0-9]+)?)")

# (表示名, 計測点, 取り出し方)
PROBE = [
    ("EAPOL-Start 送信 → EAP-Success 受信（EAP 全体）", "端末 A probe", ("start", "eap_ok")),
    ("EAP-Success 受信 → 最初の MKPDU 送信", "端末 A probe", ("eap_ok", "mka_tx")),
    ("EAP-Success 受信 → 最初の MACsec 受信（SA 成立）", "端末 A probe", ("eap_ok", "macsec_rx")),
    ("EAPOL-Start 送信 → 最初の MACsec 受信（SA 成立）", "端末 A probe", ("start", "macsec_rx")),
    ("EAPOL-Start 送信 → 最初の双方向通信（MACsec 経由の Echo 応答）", "端末 A probe", ("start", "echo")),
]
SWITCH = ("EAPOL-Start 受信 → ポート開通（認可）", "Switch", "switch_start_to_open_ms")
RADIUS = [
    ("証明書認証の開始から完了まで（TEAP 開始 → トンネル内 Identity と CN の認可）", "RADIUS",
     "証明書認証（TEAP開始→内側Identityと認可）"),
    ("認可 → nonce 送信（Verifier の nonce 発行を含む）", "RADIUS", "認可→nonce送信"),
    ("RADIUS の nonce 送信 → 証拠受信", "RADIUS", "nonce送信→証拠受信"),
    ("Verifier の検証時間（ダミー）", "RADIUS", "検証"),
    ("判定 → 最終 EAP 結果（Access-Accept）を返すまで", "RADIUS", "判定→最終結果"),
    ("EAP 開始 → 最終結果（RADIUS で見た EAP 全体）", "RADIUS", "EAP開始→最終結果"),
]
SUP = [
    ("端末のダミー証拠生成時間（ダミー。TPM の時間ではない）", "端末 A", "ダミー証拠生成"),
    ("端末の nonce 受信 → 証拠送信", "端末 A", "nonce受信→証拠送信"),
    ("端末の証拠送信 → 最終 EAP 結果", "端末 A", "証拠送信→最終EAP結果"),
]


def load(path):
    rows = []
    with open(path) as f:
        for line in f:
            if line.strip():
                rows.append(json.loads(line))
    return rows


def kv(s):
    s = re.sub(r"（[^）]*）", "", s or "")  # 説明の括弧を除く（キー名の括弧は下で戻す）
    return {k: float(v) for k, v in KV.findall(s)}


def kv_raw(s):
    return {k: float(v) for k, v in KV.findall(s or "")}


def series(rows):
    out = {}
    for r in rows:
        p = r["probe"]
        for name, _, (a, b) in PROBE:
            if a in p and b in p:
                out.setdefault(name, []).append((p[b]["mono_us"] - p[a]["mono_us"]) / 1000.0)
        v = r.get(SWITCH[2])
        if v is not None and v >= 0:
            out.setdefault(SWITCH[0], []).append(v)
        rad = kv_raw(r.get("radius"))
        for name, _, key in RADIUS:
            if key in rad and rad[key] >= 0:
                out.setdefault(name, []).append(rad[key])
        sup = kv(r.get("sup"))
        for name, _, key in SUP:
            if key in sup and sup[key] >= 0:
                out.setdefault(name, []).append(sup[key])
    return out


def stat(v):
    if not v:
        return "-", "-", "-", 0
    return ("%.1f" % statistics.median(v), "%.1f" % max(v), "%.1f" % min(v), len(v))


def fmt(x):
    return "%.3f" % x if x < 1 else "%.1f" % x


def trials_ok(rows):
    ids = []
    for r in rows:
        m = re.search(r"試行=(\S+)", r.get("sup") or "")
        n = re.search(r"試行=(\S+)", r.get("radius") or "")
        ids.append((m.group(1) if m else None, n.group(1) if n else None))
    return ids


def table(rows):
    s = series(rows)
    res = {}
    print("| 区間 | 計測点 | 試行数 | 中央値 ms | 最大 ms | 最小 ms |")
    print("| --- | --- | --- | --- | --- | --- |")
    for name, where, _ in PROBE[:1] + [SWITCH] + RADIUS + SUP + PROBE[1:]:
        v = s.get(name, [])
        res[name] = v
        if not v:
            continue
        print("| %s | %s | %d | %s | %s | %s |" % (name, where, len(v), fmt(statistics.median(v)),
                                                  fmt(max(v)), fmt(min(v))))
    return res


def main():
    a = load(sys.argv[1])
    ok = [r for r in a if r["probe"].get("result") == "echo"]
    print("# T13 集計: %s（試行 %d、最初の双方向通信まで到達 %d）\n" % (a[0]["label"] if a else "-", len(a), len(ok)))
    ids = trials_ok(a)
    pair = [x for x in ids if x[0] or x[1]]
    if pair:
        same = sum(1 for x in pair if x[0] and x[0] == x[1])
        print("試行 ID の対応（端末の計測事象と RADIUS の attest-timing 行）: %d / %d 一致\n" % (same, len(pair)))
    ra = table(ok)
    if len(sys.argv) > 2:
        b = load(sys.argv[2])
        okb = [r for r in b if r["probe"].get("result") == "echo"]
        print("\n# 比較（%s − %s）\n" % (a[0]["label"], b[0]["label"] if b else "-"))
        sb = series(okb)
        print("| 区間 | %s 中央値 ms | %s 中央値 ms | 差（中央値） ms | %s 最大 ms | %s 最大 ms |" % (
            a[0]["label"], b[0]["label"], a[0]["label"], b[0]["label"]))
        print("| --- | --- | --- | --- | --- | --- |")
        for name, _, _ in PROBE[:1] + [SWITCH] + PROBE[1:]:
            va, vb = ra.get(name, []), sb.get(name, [])
            if not va or not vb:
                continue
            ma, mb = statistics.median(va), statistics.median(vb)
            print("| %s | %s | %s | %+.1f | %s | %s |" % (name, fmt(ma), fmt(mb), ma - mb, fmt(max(va)), fmt(max(vb))))
        print("\n試行数: %s %d、%s %d" % (a[0]["label"], len(ok), b[0]["label"], len(okb)))


if __name__ == "__main__":
    main()
