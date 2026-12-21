# ビルド構成・権限の簡素化（2026-12-21）

rd_lab は製品ではなく検証環境なので、検証対象のセキュリティ機能を保ったまま、ビルド・配布・ファイル権限の扱いを簡単にした。コミット `3e99270` からの変更と、その確認結果をまとめる。使い方は [README](../README.md)、仕組みは[詳細設計書 2 章・3 章](detailed-design.md#2-ビルドと組み込み方)に書く。

## 1. 何が変わったか

| 項目 | 変更前 | 変更後 |
| --- | --- | --- |
| ビルドのコマンド | `make OSS_SOURCES=<dir> all`、`make -C src/<役割> OSS_SOURCES=<dir>` | `make`、`make -C src/<役割>` |
| OSS の tar | 自分で取得し、毎回場所を指定する | `oss-src/` になければ取得する。手で置いてもよい。どちらも展開前に SHA-256 を照合する |
| 通常のビルドの出力 | `build/dist/rd-<役割>/` と tar.gz、チェックサム、依存一覧、版、試験の道具 | `build/rd-<役割>/` に、実行ファイル、ライブラリ、設定例、テンプレートだけ |
| 配布用の tar | 必ず作る | `make dist` のときだけ `build/dist/` に作る（中身は変更前と同じ構成） |
| 変更がないときの `make` | 毎回、配布物を作り直す | 何もしない |
| 並列ビルド（`make -j4`） | 確かめていない | 使える（全体で 89 秒） |
| ログ・試験結果・pcap | 0600/0700、root の所有 | 0644/0755、`sudo` の実行元のユーザーの所有 |
| 単体試験の出力 | `tests/unit/build/` | `build/unit/`（`make clean` で消える） |

検証対象の動作（802.1X、EAP-TLS 1.3、RADIUS、CAK/CKN の導出、MKA、MACsec、認可、遮断、復旧、鍵の保護）は変えていない。設定ファイルの項目も変えていないので、これまでの設定と `secrets/` はそのまま使える。

互換性のない点:

- 出力先が `build/dist/rd-<役割>/` から `build/rd-<役割>/` に変わった。
- make の変数 `BUILD`、`VERSION`、`ARCH`、`PATCHELF` をなくした。版と CPU アーキテクチャは `make dist` が自動で決める。`OSS_SOURCES` は、`oss-src/` 以外の場所を使うときだけ指定する。

## 2. ファイル構成の比較

変わった部分だけを示す。

```text
変更前                                  変更後
Makefile                                Makefile
scripts/                                scripts/
  pki.sh                                  pki.sh
                                          mkdist.sh          ← src/common から移動（make dist 専用）
src/common/                             src/common/
  oss.mk                                  oss.mk
  print.mk                                （削除）
  mkdist.sh                               （scripts/ へ移動）
  rd_common.{c,h} ほか                    rd_common.{c,h} ほか
src/radius/                             src/radius/
  Makefile                                Makefile
  fr-sources.mk                           （削除）
tests/                                  tests/
  netns/                                  netns/
                                            macsec-frames.py ← tests/qemu4 から移動
  qemu4/（18 ファイル）                   （削除）

ビルドの出力（変更前）                  ビルドの出力（変更後）
build/                                  build/
  oss/ obj/ freeradius/                   oss/ obj/ freeradius/   中間生成物
  dist/                                   rd-radius/ rd-switch/ rd-supplicant/
    rd-<役割>/                              bin/ etc/ と、templates/ または lib/ share/ raddb/
      bin/ etc/ templates/ ...
      tools/ DEPENDS.txt VERSION          dist/                   make dist のときだけ
      MANIFEST.sha256                       rd-<役割>/ と rd-<役割>-<版>-<arch>.tar.gz
    rd-<役割>-<版>-<arch>.tar.gz
```

| ファイル | 変更前の行数 | 変更後の行数 |
| --- | --- | --- |
| `Makefile` | 20 | 19 |
| `src/common/oss.mk` | 29 | 28 |
| `src/common/print.mk` | 4 | 削除 |
| `src/radius/fr-sources.mk` | 6 | 削除 |
| `src/radius/Makefile` | 101 | 71 |
| `src/switch/Makefile` | 86 | 58 |
| `src/supplicant/Makefile` | 79 | 55 |
| `src/common/mkdist.sh` → `scripts/mkdist.sh` | 98 | 94 |
| `tests/unit/Makefile` | 53 | 23 |
| `src/common/rd_common.c` | 963 | 1009 |
| `src/common/rd_common.h` | 297 | 284 |

Makefile と mk ファイルは、合わせて 378 行から 254 行に減った。`rd_common.c` が増えたのは、所有者と権限の処理と、その説明を足したため。

### 2.1 削除したファイルと理由

| ファイル | 理由 |
| --- | --- |
| `src/common/print.mk` | 4 行のルール 1 つだけのファイル。GNU make の `--eval` で渡せるので、`oss.mk` の変数 1 つにした |
| `src/radius/fr-sources.mk` | 上流の `radiusd.mk` を読むだけの中継。上と同じ方法で、上流のファイルから直接読む |
| `tests/qemu4/` の 17 ファイル（`README.md`、`lab.sh`、`lib.sh`、`deploy.sh`、`mkguests.sh`、`mkvariants.sh`、`mon.py`、`secret-scan.sh`、`t*.sh` 9 つ） | 端末間 MACsec の版（`baseline-v0.2.3` まで）専用で、Switch で終端するいまの版では動かない。タグ `baseline-v0.2.3` に残っており、過去の[検査結果](test-results.md)はそちらで再現できる。いまも使う `macsec-frames.py` は `tests/netns/` に移した |

### 2.2 残した mk ファイル・シェルスクリプトと理由

| ファイル | 残す理由 |
| --- | --- |
| `src/common/oss.mk` | mk ファイルはこれ 1 つ。OSS の版・URL・SHA-256 と、取得・照合・展開は 3 役割で同じでなければならない。分けて書くと、版の固定が崩れやすい |
| `src/{radius,switch,supplicant}/Makefile` | 役割を単独でビルドするため。組み込む OSS ごとにビルドの方法が違う。共通のソースのコンパイルは、ソースごとに 1 つずつあったルールをパターンルールにまとめた |
| `scripts/pki.sh` | 証明書と共有秘密の発行。検証に必要 |
| `scripts/mkdist.sh` | 別の機体へ渡す tar を作る。`make dist` からだけ呼ぶ |
| `tests/netns-lab.sh`、`tests/check-secrets.sh`、`tests/switch-observe.sh`、`tests/netns/*.sh` | いまの回帰試験と試験手順で使う |
| `src/<役割>/runtime.md` | 別の機体で必要なカーネル機能の説明。`make dist` が `DEPENDS.txt` に入れる |

`patchelf` は通常のビルドに残した。上流の FreeRADIUS がライブラリにビルド機の絶対パスを埋め込むので、直さないと `build/rd-radius/` を別の場所にコピーしたときに動かない。

## 3. 権限と所有者

| 対象 | 変更後 |
| --- | --- |
| 役割のログ（組み込み wpa_supplicant のログを含む）、`log_dir`、`run_dir` | umask によらず 0644/0755。`sudo` で起動したときは実行元のユーザーの所有 |
| RADIUS の `decisions.log` | 0644。FreeRADIUS が作るので root の所有 |
| `tests/netns-lab.sh` の結果（pcap、ログ、判定） | 0644/0755。すべて `sudo` の実行元のユーザーの所有。`umask 077` をやめた |
| ビルドの出力 | 0644/0755 |
| 秘密（`scripts/pki.sh`、`tests/netns/mkvariants.sh` の出力、試験が導出した鍵） | 変更なし。0600/0700 と `umask 077` を残した。group/world から読める秘密を拒否する検査も同じ |

試験の Python が、root の所有の `__pycache__` をソースツリーに残していたことも分かったので、作らないようにした。

既存の生成物を直す方法は [README 1.4](../README.md#14-ログ試験結果の権限)に書いた。0600・root の所有のまま残っていた試験結果の写しで試し、`secrets/` を除いて 0644/0755 になることを確かめた。

## 4. `src/common` の見直し

| 関数 | 扱い | 理由 |
| --- | --- | --- |
| `rd_is_hex_string` | 削除 | 事前共有 CAK/CKN をやめた後、呼び出し元がなかった |
| `rd_install_prefix` | `rd_install_path` に統合 | 呼び出し元が `rd_install_path` だけだった |
| `rd_format_wall_time`、`rd_format_file_timestamp` | 非公開にした | ログの中だけで足りる。ログのファイル名は `rd_open_log_file` が作る |
| `rd_create_memfd_file` | `rd_render_template_memfd` に置き換え | 端末と Switch に「展開 → memfd → 消去」の同じ手順が 2 回書かれていた。消去の手順が 1 か所になった |
| `rd_make_private_directories` | `rd_make_directories` に変更 | 0700 で作る対象（ログと `run_dir`）に秘密がなかった |
| `rd_open_log_file` | 追加 | 権限と所有者の扱いを、役割のログと wpa_supplicant のログで共用する |
| 設定の読み込み、秘密の読み込みと消去、経路の確認、ログの出力 | 変更なし | 複数の役割が使っていて、重複もない |
| `rd_eap_session`、`rd_mka_status`、`rd_macsec_cipher` | 変更なし | 検証対象の機能に必要 |

`src/supplicant/main.c`、`src/switch/main.c`、`src/radius/main.c` の変更は、これらの呼び出しの置き換えと、wpa_supplicant のログを先に作る処理だけ。`src/switch/macsec_link.c` と OSS の設定（`wpa_supplicant.config`、`hostapd.config`）は変えていない。`raddb` は `decisions.log` のモードだけを変えた。

## 5. 確認結果

環境: 1 台の仮想マシン（Ubuntu 24.04.5、カーネル 6.8.0-155、4 CPU）。名前空間と veth による確認で、実機・商用 Switch では実施していない。対象は `3e99270` にこの変更を加えた作業ツリー。

| 確認 | 結果 |
| --- | --- |
| 空の状態から引数なしの `make -C src/<役割>`（OSS の tar の自動取得を含む。3 役割を同時に実行） | 終了コード 0、警告 0。rd-switch 24 秒、rd-supplicant 31 秒、rd-radius 131 秒 |
| 空の状態から `make -j4` | 終了コード 0、警告 0。89 秒 |
| 変更なしの `make` | 何もビルドしない |
| `make clean`、`make -C src/<役割> clean` | `build/` だけを消す。`oss-src/`、`logs/`、`secrets/` は残る |
| 改変した OSS の tar | SHA-256 の不一致で止まり、展開しない |
| 3 役割を `build/` から直接起動（`umask 077` の root、`sudo`） | `Ready to process requests`、`ready: embedded hostapd 2.12`、`embedded wpa_supplicant 2.12 ready` を確認。ログは 0644、`log_dir`・`run_dir` は 0755 で、実行元のユーザーの所有。`sudo` なしで削除できた |
| 共有秘密のファイルを 0644 にして起動 | `rd-radius` が拒否して終了 |
| 単体試験（ASan・UBSan あり・なし） | 96 件すべて成功（`rd_common` 78、`rd_eap_session` 18）。変更前は 101 件。削除した関数の 8 件を外し、権限などの 3 件を足した |
| netns 回帰試験（`sudo tests/netns-lab.sh`、7 組） | SM-01〜15、P2-01〜12、P3-01〜04 の 31 項目すべて合格。不合格・観測不足・未実施 0。秘密の混入の検査は 7 組とも合格 |
| 試験結果の所有者と権限 | 全ファイル 0644、全ディレクトリ 0755、すべて実行元のユーザーの所有。リポジトリに root 所有のファイルは残らない |
| `make dist` | 3 つの tar を作成。展開後の `MANIFEST.sha256` の不一致 0 |
| tar を別の場所に展開し、`build/` を見えなくして `basic` の組を実行 | 不合格 0、観測不足 0 |
| 変更前のビルドとの機械語の比較 | OSS の 122 オブジェクト、FreeRADIUS のライブラリとモジュール 6 つ、変更していない自作の 7 オブジェクトがすべて一致 |
| clang-format、cppcheck（`rd_common.c`） | 指摘 0 |

### 確かめていないこと

- 実機、商用 Switch、Ubuntu 24.04 以外の環境
- 正式な 32 項目の試験（[試験仕様書](testing/test-specification.md)）。手順書のパスと権限の記述は直したが、通しでは実施していない

### 注意点

- FreeRADIUS の `make install` は並列に実行できないので、そこだけ順に実行する。
- `/var/log/rd_lab` など、既に 0700 で作られているディレクトリは自動では直らない。README 1.4 の方法で直す。
