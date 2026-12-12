/*
 * TEAP の内側 EAP 方式 RDATTEST（端末側）。rd-supplicant の main.c が登録し、
 * 組み込みの wpa_supplicant の TEAP が phase2 "auth=RDATTEST" で呼ぶ。
 */
#ifndef ATTEST_PEER_H
#define ATTEST_PEER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "attest_evidence.h"

/* 試験用の故障注入（ダミーの範囲だけで使う。既定は none）。 */
enum rd_attest_fault {
	RD_ATTEST_FAULT_NONE,
	RD_ATTEST_FAULT_BAD_NONCE,    /* 受け取った nonce の 1 バイトを変えて証拠を作る */
	RD_ATTEST_FAULT_NO_RESPONSE,  /* nonce を受け取った後、何も返さない */
};

struct rd_attest_peer_ops {
	const struct rd_evidence_producer *producer;
	enum rd_attest_fault fault;
	/* 以下は main.c への通知・問い合わせ（eloop のスレッドで呼ばれる）。 */
	const char *(*trial)(void);
	void (*on_challenge)(const uint8_t *nonce, size_t nonce_len,
			     const uint8_t *session, long long t_us);
	void (*on_evidence)(bool sent, long long gen_us, long long t_us,
			    const char *why);
	void (*mute)(void);  /* 自端末の EAPOL 送信を止める（NO_RESPONSE 用） */
};

int rd_attest_peer_register(const struct rd_attest_peer_ops *ops);
enum rd_attest_fault rd_attest_fault_parse(const char *s);
const char *rd_attest_fault_name(enum rd_attest_fault f);

#endif /* ATTEST_PEER_H */
