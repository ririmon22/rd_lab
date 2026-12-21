/**
 * @file    rd_mka_status.h
 * @brief   hostap の KaY から MKA と SA の状態を読む公開 API。
 * @details 端末（wpa_supplicant）と Switch（hostapd）は同じ KaY のソースを使うので、状態の
 *          読み取りを共通にする。KaY の内部構造（ieee802_1x_kay_i.h）を読むだけで、変更
 *          しない。各プログラムが、リンクする hostap と同じ CFLAGS でコンパイルする。
 */
#ifndef RD_MKA_STATUS_H
#define RD_MKA_STATUS_H

#include <stdbool.h>

struct ieee802_1x_kay;

/** KaY の主参加者（principal participant）の MKA・SA の要約。 */
struct rd_mka_status
{
    bool principal; /**< 主参加者がいる */
    bool secured;   /**< MKA が MACsec の使用を決めた（対向を失うと false） */
    unsigned int live_peers;      /**< Live Peer の数 */
    unsigned int potential_peers; /**< Potential Peer の数 */
    unsigned int tx_sa_enabled;   /**< 使用中で送信が有効な送信 SA の数 */
    unsigned int rx_sa_enabled;   /**< 使用中で受信が有効な受信 SA の数 */
    bool key_server;              /**< 自身が Key Server */
    /** KaY が今使う暗号スイートが GCM-AES-256。端末の KaY は Key Server の指定に従って変わる。 */
    bool has_required_cipher;
};

/**
 * @brief KaY の主参加者の MKA・SA の状態を集める。
 * @param[in] kay KaY。NULL なら動いていないものとする。
 * @return 要約。KaY が動いていなければすべて 0。
 */
struct rd_mka_status rd_mka_status_collect(const struct ieee802_1x_kay *kay);

#endif /* RD_MKA_STATUS_H */
