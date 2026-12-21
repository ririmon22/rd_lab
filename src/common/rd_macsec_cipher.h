/**
 * @file    rd_macsec_cipher.h
 * @brief   MACsec の暗号スイートを決め、カーネルの実際の設定を確かめる（端末と Switch で共通）。
 * @details 使う暗号スイートは GCM-AES-256 だけ。MKA の状態や設定ファイルではなく、カーネルの
 *          MACsec 仮想 NIC の設定を読む。SA と鍵は扱わない。
 */
#ifndef RD_MACSEC_CIPHER_H
#define RD_MACSEC_CIPHER_H

#include <stdbool.h>
#include <stdint.h>

/** 使う暗号スイートの識別子（GCM-AES-256。linux/if_macsec.h の値）。 */
extern const uint64_t RD_MACSEC_CIPHER_SUITE;

/** OSS の KaY の暗号スイート表で GCM-AES-256 を指す番号（設定の macsec_csindex と同じ）。 */
#define RD_MACSEC_KAY_CIPHER_INDEX 1

/**
 * @brief MACsec 仮想 NIC の暗号スイートが GCM-AES-256 かを、カーネルに問い合わせて判定する。
 * @param[in] ifname 仮想 NIC の名前。
 * @retval true  GCM-AES-256。
 * @retval false 別の暗号スイート、MACsec でない、存在しない、または読めない。
 */
bool rd_macsec_uses_required_cipher(const char *ifname);

#endif /* RD_MACSEC_CIPHER_H */
