/*
 * rd-radius に組み込む Verifier（ダミーアテステーション）。
 *
 * FreeRADIUS のモジュール rlm_rd_attest（同じプロセスに dlopen される）から、
 * 同じ RADIUS 要求の処理の中で呼ばれる。端末（Calling-Station-Id）ごとに
 * EAP セッションを 1 つ持ち、次を管理する:
 *   - 証明書の認可（TEAP の外側 TLS で検証済みのクライアント証明書の CN が、
 *     トンネル内の Identity・外側の User-Name と一致し、登録済みの端末であること）
 *   - nonce の発行と、証拠（ダミー）の照合（nonce と登録済みの期待値）
 *   - 最終の Access-Accept の前の確認（証明書認証とアテステーションの両方が OK）
 *   - 区間ごとの時間計測（単調時計）と、判定の記録（decisions.log と事象ログ）
 * FreeRADIUS のヘッダには依存しない C。秘密の値は扱わない（nonce と計測値は
 * 秘密ではない）。
 */
#ifndef RD_VERIFIER_H
#define RD_VERIFIER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* 起動時（main.c）。REGISTRY: 期待値の登録ファイル、TIMEOUT_S: 証拠の期限。 */
int rd_verifier_init(const char *registry, const char *run_dir, int timeout_s);
void rd_verifier_stop(void);

/* 外側の要求（rd_lab サーバー）: EAP の応答の種類を見て区間の始まりを記録する。 */
void rd_verifier_outer_request(const char *calling, const char *user,
			       int eap_code, int eap_type);
/* 外側の Access-Challenge の送信直前（Post-Auth-Type Challenge）。 */
void rd_verifier_outer_challenge(const char *calling);
/*
 * 外側の最終判定の直前（post-auth）。ACCEPT なら、証明書認証とアテステー
 * ションの両方が OK だったかを返す（true なら受理してよい）。REJECT は記録
 * だけ。WHY に理由を入れる。
 */
bool rd_verifier_outer_final(const char *calling, const char *user,
			     bool accept, char *why, size_t why_len);

struct rd_cert_info {
	const char *cn, *issuer, *expiration, *serial;
};

/*
 * トンネル内の EAP-Response/Identity（内側）。証明書の認可を行い、OK なら
 * nonce と session を発行して 0 を返す。NG なら -1（WHY に理由）。
 */
int rd_verifier_begin(const char *calling, const char *outer_user,
		      const char *identity, const struct rd_cert_info *cert,
		      uint8_t *nonce, size_t nonce_len, uint8_t *session,
		      char *why, size_t why_len);
/*
 * トンネル内の証拠（EVIDENCE の TLV 列）。1 = OK、0 = NG（WHY に理由）。
 */
int rd_verifier_evidence(const char *calling, const uint8_t *tlvs, size_t len,
			 char *why, size_t why_len);
/* 内側方式が続けられない場合（Nak、形式不正など）の NG の記録。 */
void rd_verifier_fail(const char *calling, const char *why);

#endif /* RD_VERIFIER_H */
