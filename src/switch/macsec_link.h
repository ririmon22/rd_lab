/**
 * @file    macsec_link.h
 * @brief   アクセス NIC に対応する MACsec 仮想 NIC を作成・削除する公開 API。
 * @details 名前を固定した仮想 NIC を hostapd の KaY より先に作る。hostapd の macsec_linux
 *          ドライバは、親 NIC と SCI が同じ仮想 NIC があればそれを使う。SA・SAK の設定は
 *          ドライバの仕事で、本モジュールは扱わない。
 */
#ifndef RD_MACSEC_LINK_H
#define RD_MACSEC_LINK_H

/**
 * @brief MACsec 仮想 NIC を作る（down のまま。SA はない）。
 * @details 暗号化、送信の保護、strict 受信検証、リプレイ保護（窓 0）を有効にする。暗号
 *          スイートは GCM-AES-256 で、作った後は変えられない。hostapd のドライバは、親 NIC と
 *          SCI に加えて暗号スイートも同じ仮想 NIC だけを使う。ハードウェアオフロードは指定
 *          しない（カーネルの既定の off）。SCI は「親 NIC の MAC、ポート 1」で、KaY と同じ値。
 * @param[in] ifname        作る仮想 NIC の名前。
 * @param[in] parent_ifname 親の物理 NIC の名前。
 * @retval 0  成功。
 * @retval -1 失敗（理由をログに出す）。
 */
int rd_macsec_link_create(const char *ifname, const char *parent_ifname);

/**
 * @brief MACsec 仮想 NIC を削除する。SA とブリッジへの登録もカーネルが消す。
 * @param[in] ifname 仮想 NIC の名前。
 * @retval 0  削除した、または存在しない。
 * @retval -1 失敗（理由をログに出す）。
 */
int rd_macsec_link_delete(const char *ifname);

#endif /* RD_MACSEC_LINK_H */
