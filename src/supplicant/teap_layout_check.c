/**
 * @file    teap_layout_check.c
 * @brief   attest_peer.c が前提とする wpa_supplicant の内部構造を、ビルド時に確かめる。
 * @details attest_peer.c は外側の TEAP の状態（struct eap_teap_data、eap_teap.c の中だけで
 *          定義）の先頭を struct eap_ssl_data として読む。上流の版を上げて並びが変わったら、
 *          ここでコンパイルが失敗する。リンクはしない。
 */
#include "eap_peer/eap_teap.c"

_Static_assert(offsetof(struct eap_teap_data, ssl) == 0,
               "struct eap_teap_data must start with struct eap_ssl_data");
_Static_assert(__builtin_types_compatible_p(__typeof__(((struct eap_teap_data *)0)->ssl),
                                            struct eap_ssl_data),
               "eap_teap_data.ssl must be struct eap_ssl_data");
