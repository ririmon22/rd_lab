/**
 * @file    attest_peer.h
 * @brief   TEAP の内側 EAP 方式 RDATTEST（端末側）。
 * @details 組み込みの wpa_supplicant の TEAP が、phase2 の "auth=RDATTEST" で呼ぶ。
 */
#ifndef ATTEST_PEER_H
#define ATTEST_PEER_H

#include "tpm_device.h"

/**
 * @brief EVIDENCE を返した（または返せなかった）ことの通知。
 * @param[in] failure    NULL なら返した。それ以外は、返せなかった理由。
 * @param[in] elapsed_ms TPM の処理にかかった時間（ミリ秒、単調時計）。
 */
typedef void (*rd_attest_peer_callback)(const char *failure, double elapsed_ms);

/**
 * @brief 内側方式 RDATTEST を wpa_supplicant に登録する。
 * @param[in] tpm_settings TPM の接続先と鍵。プロセスの終了まで有効であること。
 * @param[in] on_evidence  通知先。NULL 不可。eloop のスレッドで呼ばれる。
 * @retval 0  成功。
 * @retval -1 登録できない。
 */
int rd_attest_peer_register(const struct rd_tpm_settings *tpm_settings,
                            rd_attest_peer_callback on_evidence);

#endif /* ATTEST_PEER_H */
