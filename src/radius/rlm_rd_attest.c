/*
 * rlm_rd_attest: rd-radius の Verifier（verifier.c、実行ファイルに組み込み）を
 * FreeRADIUS の接続処理につなぐモジュール。rd-radius の lib/ から dlopen され、
 * Verifier の関数は実行ファイルが公開するシンボル（-export-dynamic）を使う。
 *
 * mode = outer（rd_lab サーバー）:
 *   authorize   外側の EAP 応答の種類を見て計測を始める（EAP-Identity、TEAP 開始）
 *   post-auth   Access-Accept の直前に、証明書認証とアテステーションの両方が OK
 *               かを Verifier に確かめる。NG なら拒否に変え、EAP-Message を
 *               EAP-Failure に置き換える（TEAP が内側の拒否で失敗させるので、
 *               通常は到達しない防護）。Challenge・Reject では記録だけ。
 * mode = inner（TEAP の内側の仮想サーバー）:
 *   authorize   Auth-Type を rd_attest にする
 *   authenticate 内側の EAP を処理する:
 *     EAP-Response/Identity → 証明書の認可、nonce の発行、EAP-Request（種別 255、
 *                             CHALLENGE）を Access-Challenge で返す
 *     EAP-Response（種別 255、EVIDENCE）→ Verifier の照合。OK なら Access-Accept
 *                             （EAP-MSK は 0: この方式は鍵を導出しない。TEAP の
 *                             IMSK は 0 になる）、NG なら Access-Reject
 *     それ以外（Nak など）→ Access-Reject
 */
RCSID("rd_lab rlm_rd_attest")

#include <freeradius-devel/radiusd.h>
#include <freeradius-devel/modules.h>

#include "rd_attest_proto.h"
#include "verifier.h"

#define EAP_HDR 4
/* RFC 3748 の符号と種別（rlm_eap の内部ヘッダには依存しない）。 */
#define EAP_REQUEST 1
#define EAP_RESPONSE 2
#define EAP_SUCCESS 3
#define EAP_FAILURE 4
#define EAP_T_IDENTITY 1
#define EAP_T_NAK 3

typedef struct {
	char const *mode;
	bool outer;
} rlm_rd_attest_t;

static const CONF_PARSER module_config[] = {
	{ "mode", FR_CONF_OFFSET(PW_TYPE_STRING, rlm_rd_attest_t, mode), "inner" },
	CONF_PARSER_TERMINATOR
};

static int mod_instantiate(CONF_SECTION *conf, void *instance)
{
	rlm_rd_attest_t *inst = instance;

	if (strcmp(inst->mode, "outer") == 0) {
		inst->outer = true;
	} else if (strcmp(inst->mode, "inner") != 0) {
		cf_log_err_cs(conf, "mode must be outer or inner");
		return -1;
	}
	return 0;
}

static char const *str_of(VALUE_PAIR *list, unsigned int attr)
{
	VALUE_PAIR *vp = fr_pair_find_by_num(list, attr, 0, TAG_ANY);

	return vp ? vp->vp_strvalue : NULL;
}

/* EAP-Message の連結（RADIUS では 253 バイトごとに分かれる）。 */
static size_t eap_message(REQUEST *request, uint8_t *buf, size_t len)
{
	vp_cursor_t cursor;
	VALUE_PAIR *vp;
	size_t used = 0;

	for (vp = fr_cursor_init(&cursor, &request->packet->vps); vp;
	     vp = fr_cursor_next_by_num(&cursor, PW_EAP_MESSAGE, 0, TAG_ANY)) {
		if (vp->da->attr != PW_EAP_MESSAGE || vp->da->vendor != 0)
			continue;
		if (used + vp->vp_length > len)
			return 0;
		memcpy(buf + used, vp->vp_octets, vp->vp_length);
		used += vp->vp_length;
	}
	return used;
}

static void reply_eap(REQUEST *request, uint8_t const *eap, size_t len)
{
	VALUE_PAIR *vp;

	fr_pair_delete_by_num(&request->reply->vps, PW_EAP_MESSAGE, 0, TAG_ANY);
	vp = pair_make_reply("EAP-Message", NULL, T_OP_SET);
	if (vp)
		fr_pair_value_memcpy(vp, eap, len);
}

static void eap_simple(REQUEST *request, uint8_t code, uint8_t id)
{
	uint8_t p[4] = { code, id, 0, 4 };

	reply_eap(request, p, sizeof(p));
}

static char const *calling_of(REQUEST *request)
{
	REQUEST *outer = request->parent ? request->parent : request;

	return str_of(outer->packet->vps, PW_CALLING_STATION_ID);
}

/* ------------------------------------------------------------ outer */

static rlm_rcode_t CC_HINT(nonnull) mod_authorize(void *instance, REQUEST *request)
{
	rlm_rd_attest_t *inst = instance;
	uint8_t eap[16];
	VALUE_PAIR *vp;

	if (!inst->outer) {
		vp = pair_make_config("Auth-Type", "rd_attest", T_OP_SET);
		return vp ? RLM_MODULE_UPDATED : RLM_MODULE_FAIL;
	}
	vp = fr_pair_find_by_num(request->packet->vps, PW_EAP_MESSAGE, 0, TAG_ANY);
	if (!vp || vp->vp_length < EAP_HDR + 1)
		return RLM_MODULE_NOOP;
	memcpy(eap, vp->vp_octets, EAP_HDR + 1);
	rd_verifier_outer_request(calling_of(request),
				  request->username ? request->username->vp_strvalue :
				  str_of(request->packet->vps, PW_USER_NAME),
				  eap[0], eap[EAP_HDR]);
	return RLM_MODULE_NOOP;
}

static rlm_rcode_t CC_HINT(nonnull) mod_post_auth(void *instance, REQUEST *request)
{
	rlm_rd_attest_t *inst = instance;
	char why[512];
	bool accept;
	uint8_t eap[EAP_HDR];
	VALUE_PAIR *vp;

	if (!inst->outer)
		return RLM_MODULE_NOOP;
	switch (request->reply->code) {
	case PW_CODE_ACCESS_CHALLENGE:
		rd_verifier_outer_challenge(calling_of(request));
		return RLM_MODULE_NOOP;
	case PW_CODE_ACCESS_ACCEPT:
		accept = true;
		break;
	default:
		accept = false;
		break;
	}
	if (rd_verifier_outer_final(calling_of(request),
				    str_of(request->packet->vps, PW_USER_NAME),
				    accept, why, sizeof(why)))
		return RLM_MODULE_OK;
	/* 受理の条件を満たさない: 拒否に変え、EAP-Success を残さない。 */
	RERROR("rd_attest: Access-Accept refused: %s", why);
	vp = fr_pair_find_by_num(request->packet->vps, PW_EAP_MESSAGE, 0, TAG_ANY);
	if (vp && vp->vp_length >= EAP_HDR)
		memcpy(eap, vp->vp_octets, EAP_HDR);
	else
		memset(eap, 0, sizeof(eap));
	eap_simple(request, EAP_FAILURE, eap[1]);
	fr_pair_delete_by_num(&request->reply->vps, 16, VENDORPEC_MICROSOFT, TAG_ANY);
	fr_pair_delete_by_num(&request->reply->vps, 17, VENDORPEC_MICROSOFT, TAG_ANY);
	fr_pair_delete_by_num(&request->reply->vps, PW_EAP_MSK, 0, TAG_ANY);
	fr_pair_delete_by_num(&request->reply->vps, PW_EAP_EMSK, 0, TAG_ANY);
	vp = pair_make_reply("Reply-Message", "attestation or certificate check not completed", T_OP_SET);
	(void) vp;
	return RLM_MODULE_REJECT;
}

/* ------------------------------------------------------------ inner */

static size_t put_tlv(uint8_t *p, uint8_t type, uint8_t const *v, size_t len)
{
	p[0] = type;
	p[1] = (uint8_t) (len >> 8);
	p[2] = (uint8_t) len;
	memcpy(p + 3, v, len);
	return 3 + len;
}

static rlm_rcode_t inner_reject(REQUEST *request, uint8_t id, char const *why)
{
	RERROR("rd_attest: %s", why);
	eap_simple(request, EAP_FAILURE, id);
	request->reply->code = PW_CODE_ACCESS_REJECT;
	return RLM_MODULE_REJECT;
}

static rlm_rcode_t CC_HINT(nonnull) mod_authenticate(void *instance, REQUEST *request)
{
	rlm_rd_attest_t *inst = instance;
	uint8_t eap[1024], out[256], nonce[RD_ATTEST_NONCE_LEN],
		session[RD_ATTEST_SESSION_LEN], msk[64];
	char why[400], ident[64];
	char const *calling = calling_of(request);
	REQUEST *outer = request->parent;
	size_t len, n, plen;
	VALUE_PAIR *vp;

	if (inst->outer || !outer)
		return RLM_MODULE_NOOP;
	len = eap_message(request, eap, sizeof(eap));
	if (len < EAP_HDR + 1 || eap[0] != EAP_RESPONSE ||
	    (size_t) (eap[2] << 8 | eap[3]) > len) {
		rd_verifier_fail(calling, "内側の EAP 応答の形式が不正");
		return inner_reject(request, len >= 2 ? eap[1] : 0,
				    "malformed inner EAP response");
	}
	len = (size_t) (eap[2] << 8 | eap[3]);

	if (eap[EAP_HDR] == EAP_T_IDENTITY) {
		struct rd_cert_info c = {
			.cn = str_of(outer->packet->vps, PW_TLS_CLIENT_CERT_COMMON_NAME),
			.issuer = str_of(outer->packet->vps, PW_TLS_CLIENT_CERT_ISSUER),
			.expiration = str_of(outer->packet->vps, PW_TLS_CLIENT_CERT_EXPIRATION),
			.serial = str_of(outer->packet->vps, PW_TLS_CLIENT_CERT_SERIAL),
		};

		n = len - EAP_HDR - 1;
		if (n >= sizeof(ident))
			n = sizeof(ident) - 1;
		memcpy(ident, eap + EAP_HDR + 1, n);
		ident[n] = '\0';
		if (rd_verifier_begin(calling, str_of(outer->packet->vps, PW_USER_NAME),
				      ident, &c, nonce, sizeof(nonce), session,
				      why, sizeof(why)) < 0)
			return inner_reject(request, eap[1], why);
		/* EAP-Request（種別 255、CHALLENGE） */
		plen = EAP_HDR + 1;
		out[0] = EAP_REQUEST;
		out[1] = (uint8_t) (eap[1] + 1);
		out[EAP_HDR] = RD_ATTEST_EAP_TYPE;
		memcpy(out + plen, RD_ATTEST_MAGIC, 4);
		out[plen + 4] = RD_ATTEST_VERSION;
		out[plen + 5] = RD_ATTEST_OP_CHALLENGE;
		plen += RD_ATTEST_HDR_LEN;
		plen += put_tlv(out + plen, RD_ATTEST_TLV_NONCE, nonce, sizeof(nonce));
		plen += put_tlv(out + plen, RD_ATTEST_TLV_SESSION, session, sizeof(session));
		out[2] = (uint8_t) (plen >> 8);
		out[3] = (uint8_t) plen;
		reply_eap(request, out, plen);
		request->reply->code = PW_CODE_ACCESS_CHALLENGE;
		RDEBUG2("rd_attest: sent CHALLENGE (dummy attestation nonce)");
		return RLM_MODULE_HANDLED;
	}

	if (eap[EAP_HDR] == RD_ATTEST_EAP_TYPE) {
		uint8_t const *d = eap + EAP_HDR + 1;
		size_t dl = len - EAP_HDR - 1;

		if (dl < RD_ATTEST_HDR_LEN || memcmp(d, RD_ATTEST_MAGIC, 4) != 0 ||
		    d[4] != RD_ATTEST_VERSION || d[5] != RD_ATTEST_OP_EVIDENCE) {
			rd_verifier_fail(calling, "EVIDENCE の形式が不正");
			return inner_reject(request, eap[1], "malformed EVIDENCE");
		}
		if (!rd_verifier_evidence(calling, d + RD_ATTEST_HDR_LEN,
					  dl - RD_ATTEST_HDR_LEN, why, sizeof(why)))
			return inner_reject(request, eap[1], why);
		/* OK: TEAP がこの往復を成功として Crypto-Binding と Result に進む。 */
		memset(msk, 0, sizeof(msk));
		vp = pair_make_reply("EAP-MSK", NULL, T_OP_SET);
		if (vp)
			fr_pair_value_memcpy(vp, msk, sizeof(msk));
		eap_simple(request, EAP_SUCCESS, eap[1]);
		request->reply->code = PW_CODE_ACCESS_ACCEPT;
		return RLM_MODULE_OK;
	}

	if (eap[EAP_HDR] == EAP_T_NAK)
		rd_verifier_fail(calling, "端末が内側方式 RDATTEST を拒否（Nak）");
	else
		rd_verifier_fail(calling, "内側方式が想定外の EAP 種別");
	return inner_reject(request, eap[1], "unexpected inner EAP type");
}

extern module_t rlm_rd_attest;
module_t rlm_rd_attest = {
	.magic		= RLM_MODULE_INIT,
	.name		= "rd_attest",
	.type		= RLM_TYPE_THREAD_SAFE,
	.inst_size	= sizeof(rlm_rd_attest_t),
	.config		= module_config,
	.instantiate	= mod_instantiate,
	.methods = {
		[MOD_AUTHENTICATE]	= mod_authenticate,
		[MOD_AUTHORIZE]		= mod_authorize,
		[MOD_POST_AUTH]		= mod_post_auth,
	},
};
