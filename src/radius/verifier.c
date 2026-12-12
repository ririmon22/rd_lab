/*
 * rd-radius の Verifier（ダミーアテステーション）。説明は verifier.h。
 *
 * 判定の規則（ダミー形式）:
 *   1. 証拠の session が、この端末に発行した session と一致する
 *   2. 証拠が期限（attest_timeout 秒）内に届いた
 *   3. 形式が DUMMY で、nonce の写しが発行した nonce と一致する
 *   4. 計測値が、登録ファイルのこの端末の期待値と一致する
 * すべて満たせば OK。ダミーなので、証拠の署名・TPM・PCR・IMA ログは検証しない。
 */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/random.h>
#include <time.h>
#include <unistd.h>

#include "rd_common.h"
#include "rd_attest_proto.h"
#include "verifier.h"

#define MAX_TERMINALS 16
#define MAX_SESSIONS 64

enum vstate { V_IDLE, V_NONCE, V_OK, V_NG };

struct vsess {
	bool used;
	char calling[40];
	char user[64];
	char identity[64];
	char trial[RD_ATTEST_TRIAL_MAX + 1];
	uint8_t session[RD_ATTEST_SESSION_LEN];
	uint8_t nonce[RD_ATTEST_NONCE_LEN];
	enum vstate state;
	bool cert_ok;
	char why[300];
	char nonce_hint[20];
	long long t_eap, t_tls, t_cert, t_nonce_issued, t_nonce_sent, t_evid,
		t_verify0, t_verdict, t_final;
	long long peer_gen_us;
	bool timeout_logged;
	bool finalized;            /* 外側の最終判定を記録済み（REJECT 節の重複を避ける） */
};

static struct {
	pthread_mutex_t lock;
	struct {
		char name[64];
		uint8_t expected[RD_ATTEST_MEASUREMENT_LEN];
	} reg[MAX_TERMINALS];
	int nreg;
	char decisions[600];
	int timeout_s;
	struct vsess s[MAX_SESSIONS];
	pthread_t sweeper;
	bool running;
} V = { .lock = PTHREAD_MUTEX_INITIALIZER };

/* ------------------------------------------------------------ 記録 */

static void hex(char *out, size_t out_len, const uint8_t *p, size_t n)
{
	size_t i;

	out[0] = '\0';
	for (i = 0; i < n && 2 * i + 2 < out_len; i++)
		snprintf(out + 2 * i, 3, "%02x", p[i]);
}

static double ms(long long a, long long b)
{
	return a && b ? (double) (b - a) / 1000.0 : -1.0;
}

/* decisions.log に 1 行足す（FreeRADIUS の linelog と同じ行頭の形）。 */
static void decision(const char *kind, const struct vsess *s, const char *fmt,
		     ...)
{
	char line[2048], when[32], now[40];
	time_t t = time(NULL);
	struct tm tm;
	va_list ap;
	int fd, n;

	localtime_r(&t, &tm);
	strftime(when, sizeof(when), "%Y-%m-%d %H:%M:%S", &tm);
	rd_now(now, sizeof(now));
	n = snprintf(line, sizeof(line), "%s %s user=%s calling=%s 時刻=%s ",
		     when, kind, s->identity[0] ? s->identity : s->user,
		     s->calling, now);
	va_start(ap, fmt);
	vsnprintf(line + n, sizeof(line) - (size_t) n - 1, fmt, ap);
	va_end(ap);
	strcat(line, "\n");
	fd = open(V.decisions, O_WRONLY | O_APPEND | O_CREAT | O_CLOEXEC, 0600);
	if (fd >= 0) {
		if (write(fd, line, strlen(line)) < 0)
			rd_log("verifier", "decisions.log write failed: %s",
			       strerror(errno));
		close(fd);
	}
}

static const char *target(const struct vsess *s, char *buf, size_t len)
{
	snprintf(buf, len, "%s/%s", s->identity[0] ? s->identity :
		 s->user[0] ? s->user : "-", s->calling);
	return buf;
}

/* ------------------------------------------------------------ 登録ファイル */

static int hexbytes(const char *h, uint8_t *out, size_t n)
{
	size_t i;

	if (strlen(h) != 2 * n)
		return -1;
	for (i = 0; i < n; i++) {
		unsigned v;

		if (sscanf(h + 2 * i, "%2x", &v) != 1)
			return -1;
		out[i] = (uint8_t) v;
	}
	return 0;
}

static int load_registry(const char *path)
{
	char line[512];
	FILE *f = fopen(path, "r");
	int ln = 0;

	if (!f) {
		rd_log("verifier", "cannot read attest_registry %s: %s", path,
		       strerror(errno));
		return -1;
	}
	V.nreg = 0;
	while (fgets(line, sizeof(line), f)) {
		char name[64], val[128];

		ln++;
		if (line[0] == '#' || strspn(line, " \t\r\n") == strlen(line))
			continue;
		if (sscanf(line, "%63s %127s", name, val) != 2 ||
		    V.nreg >= MAX_TERMINALS ||
		    hexbytes(val, V.reg[V.nreg].expected,
			     RD_ATTEST_MEASUREMENT_LEN) < 0) {
			rd_log("verifier", "%s:%d: expected '<name> <64 hex>'", path,
			       ln);
			fclose(f);
			return -1;
		}
		snprintf(V.reg[V.nreg].name, sizeof(V.reg[V.nreg].name), "%s",
			 name);
		V.nreg++;
	}
	fclose(f);
	return V.nreg > 0 ? 0 : -1;
}

static const uint8_t *expected_for(const char *name)
{
	int i;

	for (i = 0; i < V.nreg; i++)
		if (strcmp(V.reg[i].name, name) == 0)
			return V.reg[i].expected;
	return NULL;
}

/* ------------------------------------------------------------ セッション */

static struct vsess *by_calling(const char *calling, bool create)
{
	struct vsess *free_slot = NULL, *oldest = NULL;
	int i;

	for (i = 0; i < MAX_SESSIONS; i++) {
		struct vsess *s = &V.s[i];

		if (s->used && strcmp(s->calling, calling) == 0)
			return s;
		if (!s->used && !free_slot)
			free_slot = s;
		if (s->used && (!oldest || s->t_eap < oldest->t_eap))
			oldest = s;
	}
	if (!create)
		return NULL;
	if (!free_slot)
		free_slot = oldest;
	memset(free_slot, 0, sizeof(*free_slot));
	free_slot->used = true;
	snprintf(free_slot->calling, sizeof(free_slot->calling), "%s", calling);
	return free_slot;
}

/* 新しい EAP セッション（外側の EAP-Response/Identity）で計測と状態を初期化する。 */
static void reset(struct vsess *s, const char *user)
{
	char calling[sizeof(s->calling)];

	memcpy(calling, s->calling, sizeof(calling));
	memset(s, 0, sizeof(*s));
	s->used = true;
	memcpy(s->calling, calling, sizeof(calling));
	snprintf(s->user, sizeof(s->user), "%s", user ? user : "");
	s->t_eap = rd_mono_us();
}

static void set_ng(struct vsess *s, const char *why)
{
	char tg[120];

	s->state = V_NG;
	s->t_verdict = rd_mono_us();
	snprintf(s->why, sizeof(s->why), "%s", why);
	decision("attest", s,
		 "事象 段階=アテステーション（ダミー） 結果=NG 理由=%s 試行=%s nonce=%s…",
		 why, s->trial[0] ? s->trial : "未受信（端末の記録とは nonce で対応付け）",
		 s->nonce_hint[0] ? s->nonce_hint : "-");
	rd_event("verifier", "アテステーション（ダミー）",
		 target(s, tg, sizeof(tg)), "NG", "%s 試行=%s", why,
		 s->trial[0] ? s->trial : "-");
}

/* 期限を過ぎても証拠が届かない端末を NG（応答なし）にする。 */
static void *sweep(void *arg)
{
	(void) arg;
	while (V.running) {
		long long now = rd_mono_us();
		int i;

		pthread_mutex_lock(&V.lock);
		for (i = 0; i < MAX_SESSIONS; i++) {
			struct vsess *s = &V.s[i];
			char why[200];

			if (!s->used || s->state != V_NONCE ||
			    now - s->t_nonce_issued <
			    (long long) V.timeout_s * 1000000LL)
				continue;
			snprintf(why, sizeof(why),
				 "応答なし: nonce 送信から %d 秒以内に証拠が届かない",
				 V.timeout_s);
			set_ng(s, why);
		}
		pthread_mutex_unlock(&V.lock);
		usleep(200000);
	}
	return NULL;
}

int rd_verifier_init(const char *registry, const char *run_dir, int timeout_s)
{
	int i;

	snprintf(V.decisions, sizeof(V.decisions), "%s/decisions.log", run_dir);
	V.timeout_s = timeout_s > 0 ? timeout_s : 10;
	if (load_registry(registry) < 0)
		return -1;
	for (i = 0; i < V.nreg; i++) {
		char h[80];

		hex(h, sizeof(h), V.reg[i].expected, 4);
		rd_log("verifier", "registered terminal %s expected measurement %s… (DUMMY attestation)",
		       V.reg[i].name, h);
	}
	V.running = true;
	if (pthread_create(&V.sweeper, NULL, sweep, NULL) != 0) {
		V.running = false;
		return -1;
	}
	rd_event("verifier", "Verifier 稼働", registry, "開始",
		 "ダミーアテステーション（TPM・Quote・PCR・IMA は検証しない）。登録端末 %d、証拠の期限 %d 秒。判定は decisions.log の attest 行",
		 V.nreg, V.timeout_s);
	return 0;
}

void rd_verifier_stop(void)
{
	if (V.running) {
		V.running = false;
		pthread_join(V.sweeper, NULL);
	}
}

/* ------------------------------------------------------------ 外側 */

void rd_verifier_outer_request(const char *calling, const char *user,
			       int eap_code, int eap_type)
{
	struct vsess *s;

	if (!calling || eap_code != 2)
		return;
	pthread_mutex_lock(&V.lock);
	if (eap_type == 1) {
		s = by_calling(calling, true);
		reset(s, user); /* 新しい EAP セッション */
	} else if (eap_type == 55) {
		s = by_calling(calling, true);
		if (!s->t_eap)
			reset(s, user);
		if (!s->t_tls)
			s->t_tls = rd_mono_us(); /* TEAP の最初の応答（ClientHello） */
	}
	pthread_mutex_unlock(&V.lock);
}

void rd_verifier_outer_challenge(const char *calling)
{
	struct vsess *s;

	if (!calling)
		return;
	pthread_mutex_lock(&V.lock);
	s = by_calling(calling, false);
	if (s && s->state == V_NONCE && !s->t_nonce_sent)
		s->t_nonce_sent = rd_mono_us(); /* nonce を載せた Challenge の送信直前 */
	pthread_mutex_unlock(&V.lock);
}

bool rd_verifier_outer_final(const char *calling, const char *user,
			     bool accept, char *why, size_t why_len)
{
	struct vsess *s;
	bool ok;
	char tg[120];

	pthread_mutex_lock(&V.lock);
	s = calling ? by_calling(calling, false) : NULL;
	if (!s) {
		snprintf(why, why_len, "この端末の Verifier のセッションがない（アテステーション未実施）");
		pthread_mutex_unlock(&V.lock);
		return !accept;
	}
	if (s->finalized && !accept) {
		/* 受理を拒否に変えた直後の Post-Auth-Type REJECT。記録済み。 */
		pthread_mutex_unlock(&V.lock);
		return true;
	}
	if (!s->user[0] && user)
		snprintf(s->user, sizeof(s->user), "%s", user);
	ok = s->cert_ok && s->state == V_OK;
	if (ok)
		snprintf(why, why_len, "証明書認証 OK、ダミーアテステーション OK");
	else
		snprintf(why, why_len, "証明書認証=%s、ダミーアテステーション=%s%s%s",
			 s->cert_ok ? "OK" : "未完了または NG",
			 s->state == V_OK ? "OK" : s->state == V_NG ? "NG" :
			 s->state == V_NONCE ? "証拠待ち" : "未実施",
			 s->why[0] ? "（" : "", s->why[0] ? s->why : "");
	if (s->why[0] && !ok)
		strncat(why, "）", why_len - strlen(why) - 1);
	s->t_final = rd_mono_us();
	decision("attest-timing", s,
		 "事象 段階=計測（RADIUS、単調時計） 結果=%s 理由=試行=%s ms: EAP開始→TEAP開始=%.1f 証明書認証（TEAP開始→内側Identityと認可）=%.1f 認可→nonce送信=%.3f nonce送信→証拠受信=%.1f 検証=%.3f 判定→最終結果=%.1f EAP開始→最終結果=%.1f 端末申告のダミー証拠生成=%.3f",
		 accept ? (ok ? "受理" : "受理を拒否に変更") : "拒否",
		 s->trial[0] ? s->trial : "-", ms(s->t_eap, s->t_tls),
		 ms(s->t_tls, s->t_cert), ms(s->t_cert, s->t_nonce_sent),
		 ms(s->t_nonce_sent, s->t_evid), ms(s->t_verify0, s->t_verdict),
		 ms(s->t_verdict, s->t_final), ms(s->t_eap, s->t_final),
		 s->peer_gen_us / 1000.0);
	rd_event("verifier", "最終判定の確認", target(s, tg, sizeof(tg)),
		 accept ? (ok ? "受理" : "拒否に変更") : "拒否", "%s 試行=%s", why,
		 s->trial[0] ? s->trial : "-");
	/* 次の EAP セッションに持ち越さない。 */
	s->finalized = true;
	s->state = V_IDLE;
	s->cert_ok = false;
	pthread_mutex_unlock(&V.lock);
	return !accept || ok;
}

/* ------------------------------------------------------------ 内側 */

int rd_verifier_begin(const char *calling, const char *outer_user,
		      const char *identity, const struct rd_cert_info *c,
		      uint8_t *nonce, size_t nonce_len, uint8_t *session,
		      char *why, size_t why_len)
{
	struct vsess *s;
	const char *res, *reason;
	char tg[120];
	bool ok;

	if (nonce_len != RD_ATTEST_NONCE_LEN)
		return -1;
	pthread_mutex_lock(&V.lock);
	s = by_calling(calling ? calling : "-", true);
	if (!s->t_eap)
		reset(s, outer_user);
	snprintf(s->identity, sizeof(s->identity), "%s", identity ? identity : "");
	/* 認可の規則は baseline の check-eap-tls と同じ（CN・Identity の一致、既知の端末）。 */
	ok = c->cn && c->cn[0] && identity && outer_user &&
		strcmp(c->cn, identity) == 0 && strcmp(c->cn, outer_user) == 0 &&
		expected_for(c->cn) != NULL;
	if (ok)
		reason = "CN が登録済みの端末で、トンネル内の Identity・外側の User-Name と一致";
	else if (!c->cn || !c->cn[0])
		reason = "証明書に CN がない";
	else if (!expected_for(c->cn))
		reason = "CN が登録外の端末";
	else
		reason = "CN と Identity（トンネル内・外側）が不一致";
	res = ok ? "許可" : "拒否";
	decision("authz", s,
		 "事象 段階=認可（証明書の CN、TEAP の外側 TLS） 結果=%s 理由=%s 証明書CN=%s 発行者=%s 有効期限=%s シリアル=%s 内側Identity=%s 外側User-Name=%s",
		 res, reason, c->cn ? c->cn : "", c->issuer ? c->issuer : "",
		 c->expiration ? c->expiration : "", c->serial ? c->serial : "",
		 identity ? identity : "", outer_user ? outer_user : "");
	s->t_cert = rd_mono_us();
	if (!ok) {
		s->cert_ok = false;
		snprintf(why, why_len, "%s", reason);
		set_ng(s, "証明書の認可が NG のため、アテステーションを行わない");
		pthread_mutex_unlock(&V.lock);
		return -1;
	}
	s->cert_ok = true;
	if (getrandom(s->nonce, sizeof(s->nonce), 0) != (ssize_t) sizeof(s->nonce) ||
	    getrandom(s->session, sizeof(s->session), 0) != (ssize_t) sizeof(s->session)) {
		snprintf(why, why_len, "nonce を作れない");
		set_ng(s, why);
		pthread_mutex_unlock(&V.lock);
		return -1;
	}
	memcpy(nonce, s->nonce, nonce_len);
	memcpy(session, s->session, sizeof(s->session));
	hex(s->nonce_hint, sizeof(s->nonce_hint), s->nonce, 8);
	s->state = V_NONCE;
	s->t_nonce_issued = rd_mono_us();
	rd_event("verifier", "アテステーション（ダミー）", target(s, tg, sizeof(tg)),
		 "nonce発行", "証明書の認可 OK の後、トンネル内で nonce=%s…（%d バイト）を送る。期限 %d 秒",
		 s->nonce_hint, RD_ATTEST_NONCE_LEN, V.timeout_s);
	pthread_mutex_unlock(&V.lock);
	return 0;
}

static const uint8_t *tlv(const uint8_t *p, size_t len, uint8_t type,
			  size_t *vlen)
{
	while (len >= 3) {
		size_t l = (size_t) p[1] << 8 | p[2];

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

/* 秘密ではないが、比較は長さ一定の時間で行う。 */
static bool same(const uint8_t *a, const uint8_t *b, size_t n)
{
	uint8_t d = 0;
	size_t i;

	for (i = 0; i < n; i++)
		d |= a[i] ^ b[i];
	return d == 0;
}

int rd_verifier_evidence(const char *calling, const uint8_t *t, size_t len,
			 char *why, size_t why_len)
{
	struct vsess *s;
	const uint8_t *sess, *fmt, *nonce, *meas, *trial, *gen, *exp;
	size_t sl = 0, fl = 0, nl = 0, ml = 0, tl = 0, gl = 0;
	char tg[120], mh[80], eh[80];
	long long t_rx = rd_mono_us();
	int ok = 0;

	pthread_mutex_lock(&V.lock);
	s = calling ? by_calling(calling, false) : NULL;
	if (!s) {
		snprintf(why, why_len, "この端末に nonce を発行していない");
		pthread_mutex_unlock(&V.lock);
		return 0;
	}
	s->t_evid = t_rx;
	s->t_verify0 = rd_mono_us();
	sess = tlv(t, len, RD_ATTEST_TLV_SESSION, &sl);
	fmt = tlv(t, len, RD_ATTEST_TLV_FORMAT, &fl);
	nonce = tlv(t, len, RD_ATTEST_TLV_NONCE, &nl);
	meas = tlv(t, len, RD_ATTEST_TLV_MEASUREMENT, &ml);
	trial = tlv(t, len, RD_ATTEST_TLV_TRIAL, &tl);
	gen = tlv(t, len, RD_ATTEST_TLV_GEN_US, &gl);
	if (trial && tl < sizeof(s->trial)) {
		memcpy(s->trial, trial, tl);
		s->trial[tl] = '\0';
	}
	if (gen && gl == 4)
		s->peer_gen_us = (long long) gen[0] << 24 | gen[1] << 16 |
			gen[2] << 8 | gen[3];
	exp = expected_for(s->identity);
	if (s->state == V_NG) {
		snprintf(why, why_len, "%s（その後に届いた証拠は使わない）", s->why);
	} else if (s->state != V_NONCE) {
		snprintf(why, why_len, "nonce を発行していない状態で証拠が届いた");
	} else if (!sess || sl != RD_ATTEST_SESSION_LEN ||
		   !same(sess, s->session, sl)) {
		snprintf(why, why_len, "session が発行したものと不一致");
	} else if (!fmt || fl != 1 || fmt[0] != RD_ATTEST_FMT_DUMMY) {
		snprintf(why, why_len, "証拠の形式が未対応（ダミー形式だけ受け付ける）");
	} else if (!nonce || nl != RD_ATTEST_NONCE_LEN ||
		   !same(nonce, s->nonce, RD_ATTEST_NONCE_LEN)) {
		snprintf(why, why_len, "nonce 不一致（発行した nonce と証拠の nonce が違う）");
	} else if (!meas || ml != RD_ATTEST_MEASUREMENT_LEN || !exp) {
		snprintf(why, why_len, "計測値がない、または期待値が未登録");
	} else if (!same(meas, exp, RD_ATTEST_MEASUREMENT_LEN)) {
		snprintf(why, why_len, "期待値不一致（計測値が登録済みの期待値と違う）");
	} else {
		ok = 1;
		snprintf(why, why_len, "nonce 一致、計測値が登録済みの期待値と一致");
	}
	hex(mh, sizeof(mh), meas && ml >= 4 ? meas : (const uint8_t *) "\0\0\0\0", 4);
	hex(eh, sizeof(eh), exp ? exp : (const uint8_t *) "\0\0\0\0", 4);
	if (ok) {
		s->state = V_OK;
		s->t_verdict = rd_mono_us();
		decision("attest", s,
			 "事象 段階=アテステーション（ダミー） 結果=OK 理由=%s 試行=%s nonce=%s… 計測値=%s… 期待値=%s… 検証=%.3f ms nonce送信→証拠受信=%.1f ms",
			 why, s->trial, s->nonce_hint, mh, eh,
			 ms(s->t_verify0, s->t_verdict),
			 ms(s->t_nonce_sent, s->t_evid));
		rd_event("verifier", "アテステーション（ダミー）",
			 target(s, tg, sizeof(tg)), "OK", "%s 試行=%s", why,
			 s->trial);
	} else if (s->state != V_NG) {
		char w[300];

		snprintf(w, sizeof(w), "%s（計測値=%s… 期待値=%s…）", why, mh, eh);
		set_ng(s, w);
	} else {
		decision("attest", s,
			 "事象 段階=アテステーション（ダミー） 結果=NG 理由=%s 試行=%s",
			 why, s->trial);
	}
	pthread_mutex_unlock(&V.lock);
	return ok;
}

void rd_verifier_fail(const char *calling, const char *why)
{
	struct vsess *s;

	pthread_mutex_lock(&V.lock);
	s = calling ? by_calling(calling, false) : NULL;
	if (s && s->state != V_NG)
		set_ng(s, why);
	pthread_mutex_unlock(&V.lock);
}
