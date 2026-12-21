/**
 * @file    attest_registry.h
 * @brief   アテステーションの登録: 端末ごとの証明書、AK、EK、PCR の期待値。
 * @details 登録ファイルは 1 行に 1 端末で、`#` から始まる行と空行は読み飛ばす。
 *            <端末名> <証明書の SHA-256> <AK のファイル> <EK のファイル> <PCR>=<値>[,...]
 *          端末名は証明書の CN。ファイルは TPM2B_PUBLIC で、相対パスは登録ファイルの場所から。
 *          値は 16 進。scripts/attest-enroll.sh が作る。秘密は含まないが、書き換えられると
 *          検証が意味を失うので、管理者だけが書けるようにする。
 */
#ifndef ATTEST_REGISTRY_H
#define ATTEST_REGISTRY_H

#include <stddef.h>
#include <stdint.h>

#include "rd_attest_message.h"
#include "tpm_crypto.h"

/** 登録できる端末の数。 */
#define RD_ATTEST_TERMINAL_MAX 16

/** 端末名の最大長（NUL を含む）。 */
#define RD_ATTEST_TERMINAL_NAME_SIZE 64

/** 1 台の端末の登録。 */
struct rd_attest_terminal
{
    char name[RD_ATTEST_TERMINAL_NAME_SIZE];
    uint8_t certificate_sha256[RD_SHA256_LENGTH]; /**< クライアント証明書（DER）のハッシュ */
    struct rd_tpm_key ak;
    struct rd_tpm_key ek;
    uint32_t pcr_mask; /**< Quote を求める PCR（ビット n が PCR n）。0 にはならない */
    size_t pcr_count;
    uint8_t pcr_values[RD_ATTEST_PCR_MAX * RD_SHA256_LENGTH]; /**< 期待値を番号順に連結 */
};

/** 登録。起動時に読み、以後は変えない。 */
struct rd_attest_registry
{
    size_t count;
    struct rd_attest_terminal terminals[RD_ATTEST_TERMINAL_MAX];
};

/**
 * @brief 登録ファイルを読む。
 * @param[in]  path       登録ファイル。
 * @param[out] registry   登録。成功・失敗のどちらでも rd_attest_registry_free で解放する。
 * @param[out] error      失敗の理由（行番号を含む）。
 * @param[in]  error_size error の容量。
 * @retval 0  成功（1 端末以上）。
 * @retval -1 読めない、形式の誤り、端末名か AK の重複、または端末がない。
 */
int rd_attest_registry_load(const char *path, struct rd_attest_registry *registry, char *error,
                            size_t error_size);

/** @brief 登録を解放する。 */
void rd_attest_registry_free(struct rd_attest_registry *registry);

/** @brief 端末名で探す。@return 登録。なければ NULL。 */
const struct rd_attest_terminal *rd_attest_registry_find(const struct rd_attest_registry *registry,
                                                         const char *name);

#endif /* ATTEST_REGISTRY_H */
