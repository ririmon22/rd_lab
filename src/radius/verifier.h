/**
 * @file    verifier.h
 * @brief   rd-radius に組み込む Verifier（ダミーアテステーション）の公開 API。
 * @details FreeRADIUS のモジュール rlm_rd_attest（同じプロセスに dlopen される）から、
 *          同じ RADIUS 要求の処理の中で呼ばれる。端末（Calling-Station-Id）ごとに
 *          EAP セッションを 1 つ持ち、次を管理する:
 *            - 証明書の認可（TEAP の外側 TLS で検証済みのクライアント証明書の CN が、
 *              トンネル内の Identity・外側の User-Name と一致し、登録済みの端末であること）
 *            - nonce の発行と、証拠（ダミー）の照合（nonce と登録済みの期待値）
 *            - 最終の Access-Accept の前の確認（証明書認証とアテステーションの両方が OK）
 *            - 区間ごとの時間計測（単調時計）と、判定の記録（decisions.log と事象ログ）
 *          FreeRADIUS のヘッダには依存しない C。秘密の値は扱わない（nonce と計測値は
 *          秘密ではない）。
 *
 *          スレッド: 公開関数は内部のロックで直列化するので、FreeRADIUS のどの
 *          スレッドから呼んでもよい。rd_verifier_start と rd_verifier_stop は
 *          main のスレッドから 1 回ずつ呼ぶ。
 */
#ifndef RD_VERIFIER_H
#define RD_VERIFIER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** 証拠の期限（attest_timeout）の既定値（秒）。 */
#define RD_VERIFIER_DEFAULT_TIMEOUT_S 10

/** 外側 TLS で検証済みのクライアント証明書の公開情報（すべて NULL 可）。 */
struct rd_verifier_cert_info
{
    const char *common_name;
    const char *issuer;
    const char *expiration;
    const char *serial;
};

/**
 * @brief 期待値の登録を読み、証拠の期限を監視するスレッドを始める。
 * @param[in] registry_path 期待値の登録ファイル（行ごとに `<端末名> <16 進 64 桁>`）。
 * @param[in] run_dir       decisions.log を置くディレクトリ。
 * @param[in] timeout_s     証拠の期限（秒）。0 以下なら RD_VERIFIER_DEFAULT_TIMEOUT_S。
 * @retval 0  成功。
 * @retval -1 登録を読めない、形式不正、1 件もない、またはスレッドを作れない。
 */
int rd_verifier_start(const char *registry_path, const char *run_dir, int timeout_s);

/**
 * @brief 期限の監視スレッドを止めて終わりを待つ。動いていなければ何もしない。
 */
void rd_verifier_stop(void);

/**
 * @brief 外側の要求の EAP 応答を見て、計測の区間の始まりを記録する。
 * @details EAP-Response/Identity なら、この端末の EAP セッションを新しく始める
 *          （前の状態を持ち越さない）。最初の EAP-Response/TEAP は TEAP の開始時刻。
 * @param[in] calling   Calling-Station-Id。NULL なら何もしない。
 * @param[in] user_name 外側の User-Name。NULL 可。
 * @param[in] eap_code  EAP の符号。Response 以外は無視する。
 * @param[in] eap_type  EAP の種別。
 */
void rd_verifier_on_outer_eap_response(const char *calling, const char *user_name, int eap_code,
                                       int eap_type);

/**
 * @brief 外側の Access-Challenge の送信直前に呼ぶ（nonce を載せた Challenge の時刻を記録）。
 * @param[in] calling Calling-Station-Id。NULL なら何もしない。
 */
void rd_verifier_on_outer_challenge(const char *calling);

/**
 * @brief 外側の最終判定の直前（post-auth）に、受理してよいかを確かめて記録する。
 * @details accept が true なら、証明書認証とアテステーションの両方が OK だったかを返す。
 *          accept が false（拒否）は記録だけ。記録の後は状態を次の EAP セッションに
 *          持ち越さない。
 * @param[in]  calling     Calling-Station-Id。NULL ならセッションなしとして扱う。
 * @param[in]  user_name   外側の User-Name。NULL 可。
 * @param[in]  accept      FreeRADIUS の判定が Access-Accept なら true。
 * @param[out] reason      理由（人が読む文）。NULL 不可。
 * @param[in]  reason_size reason の容量（バイト）。1 以上。
 * @retval true  そのまま返してよい（受理の条件を満たす、または元から拒否）。
 * @retval false 受理を拒否に変える必要がある。
 */
bool rd_verifier_check_final_decision(const char *calling, const char *user_name, bool accept,
                                      char *reason, size_t reason_size);

/**
 * @brief トンネル内の EAP-Response/Identity で、証明書の認可を行い nonce を発行する。
 * @param[in]  calling         Calling-Station-Id。NULL なら "-" として扱う。
 * @param[in]  outer_user_name 外側の User-Name。NULL なら認可は NG。
 * @param[in]  identity        トンネル内の Identity。NULL なら認可は NG。
 * @param[in]  cert            クライアント証明書の情報。NULL 不可。
 * @param[out] nonce           発行した nonce。
 * @param[in]  nonce_len       nonce の容量。RD_ATTEST_NONCE_LEN でなければ失敗。
 * @param[out] session         発行した session（RD_ATTEST_SESSION_LEN バイト）。
 * @param[out] reason          NG の理由。NULL 不可。
 * @param[in]  reason_size     reason の容量（バイト）。1 以上。
 * @retval 0  認可 OK で nonce を発行した。
 * @retval -1 認可 NG、nonce を作れない、または nonce_len が不正。nonce と session は
 *            書かない。nonce_len が不正な場合は reason も書かない。
 */
int rd_verifier_issue_challenge(const char *calling, const char *outer_user_name,
                                const char *identity, const struct rd_verifier_cert_info *cert,
                                uint8_t *nonce, size_t nonce_len, uint8_t *session, char *reason,
                                size_t reason_size);

/**
 * @brief トンネル内の証拠（EVIDENCE の TLV 列）を照合する。
 * @param[in]  calling     Calling-Station-Id。NULL ならセッションなしとして NG。
 * @param[in]  tlvs        TLV の列（信頼しない入力）。tlvs_len が 0 なら NULL 可。
 * @param[in]  tlvs_len    列の長さ（バイト）。
 * @param[out] reason      判定の理由。NULL 不可。
 * @param[in]  reason_size reason の容量（バイト）。1 以上。
 * @retval true  OK（session・期限・形式・nonce・計測値のすべてが一致）。
 * @retval false NG。
 */
bool rd_verifier_verify_evidence(const char *calling, const uint8_t *tlvs, size_t tlvs_len,
                                 char *reason, size_t reason_size);

/**
 * @brief 内側方式が続けられない場合（Nak、形式不正など）の NG を記録する。
 * @details すでに NG の場合とセッションがない場合は何もしない。
 * @param[in] calling Calling-Station-Id。NULL なら何もしない。
 * @param[in] reason  理由。NULL 不可。
 */
void rd_verifier_record_failure(const char *calling, const char *reason);

#endif /* RD_VERIFIER_H */
