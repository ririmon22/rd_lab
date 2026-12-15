/**
 * @file    attest_peer.h
 * @brief   TEAP の内側 EAP 方式 RDATTEST（端末側）の公開 API。
 * @details rd-supplicant の main.c が登録し、組み込みの wpa_supplicant の TEAP が phase2
 *          "auth=RDATTEST" で呼ぶ。OSS のヘッダには依存しない。
 */
#ifndef ATTEST_PEER_H
#define ATTEST_PEER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "attest_evidence.h"

/** 試験用の故障注入（ダミーの範囲だけで使う。既定は NONE）。 */
enum rd_attest_fault
{
    RD_ATTEST_FAULT_NONE,
    RD_ATTEST_FAULT_BAD_NONCE, /**< 受け取った nonce の 1 バイトを変えて証拠を作る */
    RD_ATTEST_FAULT_NO_RESPONSE, /**< nonce を受け取った後、何も返さない */
};

/**
 * @brief 内側方式の設定と、main.c への通知・問い合わせ。
 * @details 関数ポインタは eloop のスレッドで呼ばれる。NULL のものは呼ばない
 *          （producer は NULL 不可）。
 */
struct rd_attest_peer_ops
{
    const struct rd_evidence_producer *producer; /**< 証拠生成処理。NULL 不可 */
    enum rd_attest_fault fault;                  /**< 試験用の故障注入 */
    /** 現在の試行 ID を返す（証拠の TRIAL に入れる）。 */
    const char *(*current_trial_id)(void);
    /** CHALLENGE を受け取った。received_us は単調時計（マイクロ秒）。 */
    void (*on_challenge)(const uint8_t *nonce, size_t nonce_len, const uint8_t *session_id,
                         int64_t received_us);
    /**
     * 証拠を送った（sent = true）、または送らなかった（reason に理由）。
     * generation_us は生成処理の時間、sent_us は単調時計（マイクロ秒）。
     */
    void (*on_evidence)(bool sent, int64_t generation_us, int64_t sent_us, const char *reason);
    /** 自端末の EAPOL 送信を止める（RD_ATTEST_FAULT_NO_RESPONSE 用）。 */
    void (*mute_eapol_transmit)(void);
};

/**
 * @brief 内側方式 RDATTEST を wpa_supplicant の EAP peer 方式として登録する。
 * @param[in] ops 設定と通知先。NULL 不可。プロセスの終了まで有効であること（写さない）。
 * @retval 0  成功。
 * @retval -1 登録できない。
 */
int rd_attest_peer_register(const struct rd_attest_peer_ops *ops);

/**
 * @brief 設定 attest_fault の値を解釈する。
 * @param[in]  name  none / bad_nonce / no_response。NULL と空文字列は none。
 * @param[out] fault 結果。NULL 不可。失敗時は変えない。
 * @retval true  解釈できた。
 * @retval false 未知の値。
 */
bool rd_attest_fault_parse(const char *name, enum rd_attest_fault *fault);

/**
 * @brief 故障注入の名前（ログ用）を返す。
 * @return 静的な文字列。未知の値は "none"。
 */
const char *rd_attest_fault_name(enum rd_attest_fault fault);

#endif /* ATTEST_PEER_H */
