/*
 * TEAP の内側 EAP 方式 RDATTEST（端末側、EAP 種別 255 = RFC 3748 Experimental）。
 *
 * TEAP のトンネルの中で Verifier（rd-radius）から CHALLENGE（nonce）を受け、
 * 証拠生成処理（attest_evidence.h。今回はダミー）で証拠を作り、EVIDENCE を
 * 返す。判定は Verifier が行い、結果は TEAP の Intermediate-Result / Result
 * TLV と最終の EAP-Success / EAP-Failure で端末に届く。この方式は鍵を導出しない
 * （TEAP の IMSK は 0 になる。RFC 7170 5.2）。
 */
#include "includes.h"

#include "common.h"
#include "eap_peer/eap_i.h"
#include "eap_peer/eap_methods.h"

#include "rd_attest_proto.h"
#include "rd_common.h"
#include "attest_peer.h"

static const struct rd_attest_peer_ops *ops;

enum rd_attest_fault rd_attest_fault_parse(const char *s)
{
	if (!s || !*s || os_strcmp(s, "none") == 0)
		return RD_ATTEST_FAULT_NONE;
	if (os_strcmp(s, "bad_nonce") == 0)
		return RD_ATTEST_FAULT_BAD_NONCE;
	if (os_strcmp(s, "no_response") == 0)
		return RD_ATTEST_FAULT_NO_RESPONSE;
	return (enum rd_attest_fault) -1;
}

const char *rd_attest_fault_name(enum rd_attest_fault f)
{
	switch (f) {
	case RD_ATTEST_FAULT_BAD_NONCE:
		return "bad_nonce";
	case RD_ATTEST_FAULT_NO_RESPONSE:
		return "no_response";
	default:
		return "none";
	}
}

static void * rdattest_init(struct eap_sm *sm)
{
	(void) sm;
	return os_zalloc(1); /* 状態は持たない（1 往復の方式） */
}

static void rdattest_deinit(struct eap_sm *sm, void *priv)
{
	(void) sm;
	os_free(priv);
}

/* TLV 列から TYPE の値を探す。見つかれば値と長さを返す。 */
static const u8 * tlv_find(const u8 *p, size_t len, u8 type, size_t *vlen)
{
	while (len >= 3) {
		size_t l = WPA_GET_BE16(p + 1);

		if (l > len - 3)
			return NULL;
		if (p[0] == type) {
			*vlen = l;
			return p + 3;
		}
		p += 3 + l;
		len -= 3 + l;
	}
	return NULL;
}

static struct wpabuf * fail(struct eap_method_ret *ret, const char *why)
{
	ret->methodState = METHOD_DONE;
	ret->decision = DECISION_FAIL;
	if (ops && ops->on_evidence)
		ops->on_evidence(false, 0, rd_mono_us(), why);
	return NULL;
}

static struct wpabuf * rdattest_process(struct eap_sm *sm, void *priv,
					struct eap_method_ret *ret,
					const struct wpabuf *reqData)
{
	const u8 *pos, *nonce, *session;
	size_t len, nlen, slen;
	u8 nbuf[64], tlv[512];
	struct rd_evidence_buf out = { tlv, sizeof(tlv), 0 };
	struct rd_evidence_req req;
	struct wpabuf *resp;
	const char *trial;
	long long t_rx, t0, gen_us;
	u8 fmt;
	u32 gen32;

	(void) sm;
	(void) priv;
	pos = eap_hdr_validate(EAP_VENDOR_IETF,
			       (enum eap_type) RD_ATTEST_EAP_TYPE, reqData, &len);
	if (!pos) {
		ret->ignore = true;
		return NULL;
	}
	t_rx = rd_mono_us();
	ret->ignore = false;
	ret->allowNotifications = true;
	if (len < RD_ATTEST_HDR_LEN || os_memcmp(pos, RD_ATTEST_MAGIC, 4) != 0 ||
	    pos[4] != RD_ATTEST_VERSION || pos[5] != RD_ATTEST_OP_CHALLENGE)
		return fail(ret, "CHALLENGE の形式が不正");
	nonce = tlv_find(pos + RD_ATTEST_HDR_LEN, len - RD_ATTEST_HDR_LEN,
			 RD_ATTEST_TLV_NONCE, &nlen);
	session = tlv_find(pos + RD_ATTEST_HDR_LEN, len - RD_ATTEST_HDR_LEN,
			   RD_ATTEST_TLV_SESSION, &slen);
	if (!nonce || nlen == 0 || nlen > sizeof(nbuf) || !session ||
	    slen != RD_ATTEST_SESSION_LEN)
		return fail(ret, "CHALLENGE に nonce または session がない");
	if (ops->on_challenge)
		ops->on_challenge(nonce, nlen, session, t_rx);

	if (ops->fault == RD_ATTEST_FAULT_NO_RESPONSE) {
		/* 試験用: 証拠を返さず、以後このセッションの EAPOL を送らない。 */
		if (ops->mute)
			ops->mute();
		return fail(ret, "試験用の故障注入 no_response: 証拠を返さない");
	}

	os_memcpy(nbuf, nonce, nlen);
	if (ops->fault == RD_ATTEST_FAULT_BAD_NONCE)
		nbuf[0] ^= 0x01; /* 試験用: 受け取ったものと違う nonce で証拠を作る */
	req.identity = NULL;
	req.nonce = nbuf;
	req.nonce_len = nlen;

	trial = ops->trial ? ops->trial() : "";
	fmt = (u8) ops->producer->format;
	if (attest_tlv_put(&out, RD_ATTEST_TLV_SESSION, session, slen) < 0 ||
	    attest_tlv_put(&out, RD_ATTEST_TLV_FORMAT, &fmt, 1) < 0 ||
	    attest_tlv_put(&out, RD_ATTEST_TLV_PRODUCER, ops->producer->name,
			   os_strlen(ops->producer->name)) < 0 ||
	    attest_tlv_put(&out, RD_ATTEST_TLV_TRIAL, trial,
			   os_strlen(trial)) < 0)
		return fail(ret, "証拠の組み立てに失敗");
	t0 = rd_mono_us();
	if (ops->producer->generate(&req, &out) < 0)
		return fail(ret, "証拠生成処理が失敗");
	gen_us = rd_mono_us() - t0;
	gen32 = gen_us > 0xffffffffLL ? 0xffffffffU : (u32) gen_us;
	WPA_PUT_BE32(nbuf, gen32);
	if (attest_tlv_put(&out, RD_ATTEST_TLV_GEN_US, nbuf, 4) < 0)
		return fail(ret, "証拠の組み立てに失敗");

	resp = eap_msg_alloc(EAP_VENDOR_IETF, (enum eap_type) RD_ATTEST_EAP_TYPE,
			     RD_ATTEST_HDR_LEN + out.used, EAP_CODE_RESPONSE,
			     eap_get_id(reqData));
	if (!resp)
		return fail(ret, "メモリ不足");
	wpabuf_put_data(resp, RD_ATTEST_MAGIC, 4);
	wpabuf_put_u8(resp, RD_ATTEST_VERSION);
	wpabuf_put_u8(resp, RD_ATTEST_OP_EVIDENCE);
	wpabuf_put_data(resp, out.data, out.used);

	/* 判定は Verifier が行う。ここでは「条件付き成功」で TEAP の Result を待つ。 */
	ret->methodState = METHOD_DONE;
	ret->decision = DECISION_COND_SUCC;
	if (ops->on_evidence)
		ops->on_evidence(true, gen_us, rd_mono_us(), NULL);
	return resp;
}

int rd_attest_peer_register(const struct rd_attest_peer_ops *o)
{
	struct eap_method *eap;

	ops = o;
	eap = eap_peer_method_alloc(EAP_PEER_METHOD_INTERFACE_VERSION,
				    EAP_VENDOR_IETF,
				    (enum eap_type) RD_ATTEST_EAP_TYPE,
				    RD_ATTEST_METHOD_NAME);
	if (!eap)
		return -1;
	eap->init = rdattest_init;
	eap->deinit = rdattest_deinit;
	eap->process = rdattest_process;
	return eap_peer_method_register(eap);
}
