/**
 * @file    attest_registry.c
 * @brief   アテステーションの登録ファイルの読み込み。契約は attest_registry.h。
 */
#include "attest_registry.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/** 1 行の最大長（NUL を含む）。 */
#define LINE_SIZE 2048

/** SHA-256 バンクの PCR の数。 */
#define PCR_COUNT 24

/** @brief 16 進 64 桁を 32 バイトにする。 */
static bool parse_sha256(const char *text, uint8_t out[RD_SHA256_LENGTH])
{
    if (strlen(text) != 2 * RD_SHA256_LENGTH || strspn(text, "0123456789abcdefABCDEF") !=
                                                    2 * RD_SHA256_LENGTH)
    {
        return false;
    }
    for (size_t i = 0; i < RD_SHA256_LENGTH; i++)
    {
        const char digits[] = {text[2 * i], text[2 * i + 1], '\0'};

        out[i] = (uint8_t)strtoul(digits, NULL, 16);
    }
    return true;
}

/** @brief `<番号>=<値>[,...]` を読む。番号は昇順に限る（TPM の Quote の順と同じ）。 */
static bool parse_pcrs(char *text, struct rd_attest_terminal *terminal)
{
    char *rest = text;
    char *item;
    unsigned long previous = 0;

    while ((item = strsep(&rest, ",")) != NULL)
    {
        char *value = item;
        const char *number_text = strsep(&value, "=");
        char *end = NULL;
        const unsigned long number = strtoul(number_text, &end, 10);

        if (value == NULL || end == number_text || *end != '\0' || number >= PCR_COUNT ||
            (terminal->pcr_count > 0 && number <= previous) ||
            terminal->pcr_count == RD_ATTEST_PCR_MAX ||
            !parse_sha256(value, terminal->pcr_values + terminal->pcr_count * RD_SHA256_LENGTH))
        {
            return false;
        }
        terminal->pcr_mask |= UINT32_C(1) << number;
        terminal->pcr_count++;
        previous = number;
    }
    return terminal->pcr_count > 0;
}

/** @brief 公開鍵のファイルを読む。相対パスは登録ファイルのディレクトリから。 */
static const char *load_key(const char *registry_path, const char *key_path,
                            enum rd_tpm_key_role role, struct rd_tpm_key *key)
{
    char path[PATH_MAX];
    const char *slash = strrchr(registry_path, '/');
    const int directory_length =
        key_path[0] == '/' || slash == NULL ? 0 : (int)(slash - registry_path + 1);

    if (snprintf(path, sizeof(path), "%.*s%s", directory_length, registry_path, key_path) >=
        (int)sizeof(path))
    {
        return "公開鍵のパスが長すぎる";
    }
    return rd_tpm_key_load(path, role, key);
}

/** @brief 1 行を読み、registry に足す。@return NULL なら成功。失敗なら理由。 */
static const char *parse_line(const char *registry_path, char *line,
                              struct rd_attest_registry *registry)
{
    enum
    {
        FIELD_NAME,
        FIELD_CERTIFICATE,
        FIELD_AK,
        FIELD_EK,
        FIELD_PCRS,
        FIELD_COUNT
    };
    char *fields[FIELD_COUNT + 1] = {NULL};
    char *save = NULL;
    size_t count = 0;

    for (char *field = strtok_r(line, " \t\r\n", &save); field != NULL && count <= FIELD_COUNT;
         field = strtok_r(NULL, " \t\r\n", &save))
    {
        fields[count++] = field;
    }
    if (count != FIELD_COUNT)
    {
        return "項目は 5 つ（端末名、証明書、AK、EK、PCR）";
    }
    if (registry->count == RD_ATTEST_TERMINAL_MAX)
    {
        return "端末が多すぎる";
    }
    if (strlen(fields[FIELD_NAME]) >= RD_ATTEST_TERMINAL_NAME_SIZE ||
        rd_attest_registry_find(registry, fields[FIELD_NAME]) != NULL)
    {
        return "端末名が長すぎる、または重複";
    }
    /* 途中で失敗しても rd_attest_registry_free が解放できるように、先に数える。 */
    struct rd_attest_terminal *terminal = &registry->terminals[registry->count++];

    memcpy(terminal->name, fields[FIELD_NAME], strlen(fields[FIELD_NAME]) + 1);
    if (!parse_sha256(fields[FIELD_CERTIFICATE], terminal->certificate_sha256))
    {
        return "証明書の SHA-256 が 16 進 64 桁でない";
    }
    if (!parse_pcrs(fields[FIELD_PCRS], terminal))
    {
        return "PCR の指定が不正（昇順の <番号>=<16 進 64 桁> を最大 8 個）";
    }
    const char *failure =
        load_key(registry_path, fields[FIELD_AK], RD_TPM_ATTESTATION_KEY, &terminal->ak);

    if (failure == NULL)
    {
        failure = load_key(registry_path, fields[FIELD_EK], RD_TPM_ENDORSEMENT_KEY, &terminal->ek);
    }
    for (size_t i = 0; failure == NULL && i + 1 < registry->count; i++)
    {
        if (memcmp(registry->terminals[i].ak.name, terminal->ak.name, sizeof(terminal->ak.name)) ==
            0)
        {
            failure = "別の端末と同じ AK";
        }
    }
    return failure;
}

int rd_attest_registry_load(const char *path, struct rd_attest_registry *registry, char *error,
                            size_t error_size)
{
    char line[LINE_SIZE];
    const char *failure = NULL;
    unsigned int number = 0;
    FILE *file = fopen(path, "r");

    memset(registry, 0, sizeof(*registry));
    if (file == NULL)
    {
        snprintf(error, error_size, "%s を開けない", path);
        return -1;
    }
    while (failure == NULL && fgets(line, sizeof(line), file) != NULL)
    {
        number++;
        if (strchr(line, '\n') == NULL && !feof(file))
        {
            failure = "行が長すぎる";
        }
        else if (line[0] != '#' && line[strspn(line, " \t\r\n")] != '\0')
        {
            failure = parse_line(path, line, registry);
        }
    }
    if (failure == NULL && ferror(file))
    {
        failure = "読み込みの失敗";
    }
    if (failure == NULL && registry->count == 0)
    {
        failure = "端末の登録がない";
    }
    fclose(file);
    if (failure != NULL)
    {
        snprintf(error, error_size, "%s の %u 行目: %s", path, number, failure);
        return -1;
    }
    return 0;
}

void rd_attest_registry_free(struct rd_attest_registry *registry)
{
    for (size_t i = 0; i < registry->count; i++)
    {
        rd_tpm_key_free(&registry->terminals[i].ak);
        rd_tpm_key_free(&registry->terminals[i].ek);
    }
    registry->count = 0;
}

const struct rd_attest_terminal *rd_attest_registry_find(const struct rd_attest_registry *registry,
                                                         const char *name)
{
    for (size_t i = 0; i < registry->count; i++)
    {
        if (strcmp(registry->terminals[i].name, name) == 0)
        {
            return &registry->terminals[i];
        }
    }
    return NULL;
}
