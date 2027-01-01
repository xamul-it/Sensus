/* tls.c - see tls.h. The phone's certificate is not checked: over a cable from the phone in the car there is nobody else
 * it could be, and what a phone shows here is its own matter. It is written to the log. */
#include "tls.h"

static void say(tls *t, const char *f, ...)
{
  char line[400];
  va_list ap;
  va_start(ap, f);
  fmt_v(line, sizeof line, f, ap);
  va_end(ap);
  t->log(t->ctx, line);
}

/* the readable parts of a name in DER */
static void readable(char *out, int cap, int *n, const u8 *p, u32 len)
{
  for (u32 i = 0; i < len; i++) {
    int ok = p[i] >= 32 && p[i] < 127;
    if (!ok && (*n == 0 || out[*n - 1] == ' ')) continue;
    if (*n < cap - 1) out[(*n)++] = ok ? (char)p[i] : ' ';
  }
  out[*n] = 0;
}

/* ---- the phone's certificate ---- */
#define T_CHECK(c) ((tls *)((char *)(c) - offsetof(tls, check)))
static void subject_part(void *ctx, const void *p, size_t n) { tls *t = ctx; readable(t->subject, sizeof t->subject, &t->subject_n, p, (u32)n); }
static void c_start_chain(const br_x509_class **c, const char *name) { (void)name; T_CHECK(c)->certs = 0; }
static void c_start_cert(const br_x509_class **c, uint32_t n)
{
  tls *t = T_CHECK(c);
  if (t->certs++) return;
  t->cert_len = 0; t->subject_n = 0;
  if (n > sizeof t->cert) say(t, "the phone's certificate is too large: %u bytes", (u32)n);
}
static void c_append(const br_x509_class **c, const unsigned char *p, size_t n)
{
  tls *t = T_CHECK(c);
  if (t->certs != 1) return;
  if (t->cert_len + n <= sizeof t->cert) memcpy(t->cert + t->cert_len, p, n);
  t->cert_len += (u32)n;
}
static void c_end_cert(const br_x509_class **c) { (void)c; }
static unsigned c_end_chain(const br_x509_class **c)
{
  tls *t = T_CHECK(c);
  if (!t->certs) { say(t, "the phone sent no certificate"); return BR_ERR_X509_EMPTY_CHAIN; }
  if (t->cert_len > sizeof t->cert) return BR_ERR_X509_UNSUPPORTED;
  const br_x509_pkey *k = id_read(&t->first, t->cert, t->cert_len, subject_part, t);
  say(t, "the phone's certificate: %d in the chain, first %u bytes", t->certs, t->cert_len);
  if (!k) { say(t, "  it cannot be read, error %d", br_x509_decoder_last_error(&t->first)); return BR_ERR_X509_UNSUPPORTED; }
  say(t, "  key: %s", k->key_type == BR_KEYTYPE_RSA ? "RSA" : "EC");
  return 0;
}
static const br_x509_pkey *c_pkey(const br_x509_class *const *c, unsigned *usages)
{
  if (usages) *usages = BR_KEYTYPE_KEYX | BR_KEYTYPE_SIGN;
  return br_x509_decoder_get_pkey(&T_CHECK(c)->first);
}
static const br_x509_class check_class = { sizeof(tls), c_start_chain, c_start_cert, c_append, c_end_cert, c_end_chain, c_pkey };

/* ---- our certificate: BearSSL does the work, the log says what the phone asked for ---- */
#define T_SHOW(c) ((tls *)((char *)(c) - offsetof(tls, show)))
static void s_start_list(const br_ssl_client_certificate_class **c)
{
  tls *t = T_SHOW(c);
  t->asked = 1; t->issuers = 0;
  (*t->inner)->start_name_list(t->inner);
}
static void s_start_name(const br_ssl_client_certificate_class **c, size_t n)
{
  tls *t = T_SHOW(c);
  t->issuers++; t->issuer_n = 0;
  (*t->inner)->start_name(t->inner, n);
}
static void s_append(const br_ssl_client_certificate_class **c, const unsigned char *p, size_t n)
{
  tls *t = T_SHOW(c);
  readable(t->issuer, sizeof t->issuer, &t->issuer_n, p, (u32)n);
  (*t->inner)->append_name(t->inner, p, n);
}
static void s_end_name(const br_ssl_client_certificate_class **c)
{
  tls *t = T_SHOW(c);
  if (t->issuers <= 8) say(t, "the phone trusts certificates issued by: %s", t->issuer);
  (*t->inner)->end_name(t->inner);
}
static void s_end_list(const br_ssl_client_certificate_class **c)
{
  tls *t = T_SHOW(c);
  if (!t->issuers) say(t, "the phone asks for a certificate and does not say whose it trusts");
  (*t->inner)->end_name_list(t->inner);
}
static void s_choose(const br_ssl_client_certificate_class **c, const br_ssl_client_context *cc, uint32_t types, br_ssl_client_certificate *choice)
{
  tls *t = T_SHOW(c);
  (*t->inner)->choose(t->inner, cc, types, choice);
  say(t, "certificate asked for (kinds %x): %s", (u32)types, choice->chain_len ? "ours is sent" : "ours does not fit, none is sent");
}
static uint32_t s_keyx(const br_ssl_client_certificate_class **c, unsigned char *p, size_t *n) { tls *t = T_SHOW(c); return (*t->inner)->do_keyx(t->inner, p, n); }
static size_t s_sign(const br_ssl_client_certificate_class **c, int hash, size_t hv, unsigned char *p, size_t n)
{
  tls *t = T_SHOW(c);
  size_t r = (*t->inner)->do_sign(t->inner, hash, hv, p, n);
  say(t, "signed with our key: %s", r ? "ok" : "FAILED");
  return r;
}
static const br_ssl_client_certificate_class show_class = { sizeof(tls), s_start_list, s_start_name, s_append, s_end_name, s_end_list, s_choose, s_keyx, s_sign };

void tls_start(tls *t, const identity *id, const u8 seed[32], void (*log)(void *, const char *), void *ctx)
{
  memset(t, 0, sizeof *t);
  t->log = log; t->ctx = ctx;
  br_ssl_client_init_full(&t->cc, &t->unused, 0, 0);
  /* the plain table-based AES: several times as fast as the constant-time one, and nobody can time it here */
  br_ssl_engine_set_aes_ctr(&t->cc.eng, &br_aes_big_ctr_vtable);
  br_ssl_engine_set_aes_cbc(&t->cc.eng, &br_aes_big_cbcenc_vtable, &br_aes_big_cbcdec_vtable);
  t->check = &check_class;
  br_ssl_engine_set_x509(&t->cc.eng, &t->check);
  if (id && id->key_type == BR_KEYTYPE_RSA)
    br_ssl_client_set_single_rsa(&t->cc, id->chain, (size_t)id->count, &id->rsa, br_rsa_pkcs1_sign_get_default());
  else if (id && id->key_type == BR_KEYTYPE_EC)
    br_ssl_client_set_single_ec(&t->cc, id->chain, (size_t)id->count, &id->ec, BR_KEYTYPE_SIGN, (unsigned)id->issuer_type,
                                br_ec_get_default(), br_ecdsa_sign_asn1_get_default());
  if (id && id->key_type) {
    t->inner = t->cc.client_auth_vtable;
    t->show = &show_class;
    br_ssl_client_set_client_certificate(&t->cc, &t->show);
  }
  br_ssl_engine_set_buffers_bidi(&t->cc.eng, t->in, sizeof t->in, t->out, sizeof t->out);
  br_ssl_engine_inject_entropy(&t->cc.eng, seed, 32);
  if (!br_ssl_client_reset(&t->cc, 0, 0)) say(t, "TLS cannot start, error %d", br_ssl_engine_last_error(&t->cc.eng));
}

static void drain(tls *t, void (*send)(void *, const u8 *, u32), void (*got)(void *, const u8 *, u32))
{
  for (;;) {
    unsigned s = br_ssl_engine_current_state(&t->cc.eng);
    size_t n;
    u8 *b;
    if (s & BR_SSL_RECVAPP) {
      b = br_ssl_engine_recvapp_buf(&t->cc.eng, &n);
      got(t->ctx, b, (u32)n);
      br_ssl_engine_recvapp_ack(&t->cc.eng, n);
    } else if (s & BR_SSL_SENDREC) {
      b = br_ssl_engine_sendrec_buf(&t->cc.eng, &n);
      send(t->ctx, b, (u32)n);
      br_ssl_engine_sendrec_ack(&t->cc.eng, n);
    } else return;
  }
}

int tls_push(tls *t, const u8 *p, u32 n, void (*send)(void *, const u8 *, u32), void (*got)(void *, const u8 *, u32))
{
  drain(t, send, got);
  while (n) {
    if (!(br_ssl_engine_current_state(&t->cc.eng) & BR_SSL_RECVREC)) break;
    size_t room;
    u8 *b = br_ssl_engine_recvrec_buf(&t->cc.eng, &room);
    if (room > n) room = n;
    memcpy(b, p, room);
    br_ssl_engine_recvrec_ack(&t->cc.eng, room);
    p += room; n -= (u32)room;
    drain(t, send, got);
  }
  return br_ssl_engine_current_state(&t->cc.eng) == BR_SSL_CLOSED || n ? -1 : 0;
}

int tls_ready(tls *t) { return (br_ssl_engine_current_state(&t->cc.eng) & BR_SSL_SENDAPP) != 0; }

int tls_encrypt(tls *t, const u8 *p, u32 n, u8 *out, u32 cap)
{
  size_t room;
  u32 o = 0;
  if (!tls_ready(t)) return -1;
  while (n) {
    u8 *b = br_ssl_engine_sendapp_buf(&t->cc.eng, &room);
    if (!b || !room) return -1;
    if (room > n) room = n;
    memcpy(b, p, room);
    br_ssl_engine_sendapp_ack(&t->cc.eng, room);
    p += room; n -= (u32)room;
    br_ssl_engine_flush(&t->cc.eng, 0);
    while (br_ssl_engine_current_state(&t->cc.eng) & BR_SSL_SENDREC) {
      b = br_ssl_engine_sendrec_buf(&t->cc.eng, &room);
      if (o + room > cap) return -1;
      memcpy(out + o, b, room);
      o += (u32)room;
      br_ssl_engine_sendrec_ack(&t->cc.eng, room);
    }
  }
  return (int)o;
}

const char *tls_error(tls *t, char *out, int cap)
{
  static const struct { int code; const char *text; } alerts[] = {
    { 40, "handshake failure" }, { 41, "no certificate" }, { 42, "bad certificate: the phone does not accept ours" }, { 43, "unsupported certificate" },
    { 44, "certificate revoked" }, { 45, "certificate expired: is the car's date right?" }, { 46, "certificate unknown: the phone does not accept ours" },
    { 47, "illegal parameter" }, { 48, "unknown authority: the phone does not trust who signed our certificate" }, { 49, "access denied" },
    { 50, "decode error" }, { 51, "decrypt error" }, { 70, "protocol version" }, { 71, "insufficient security" }, { 80, "internal error" }, { 90, "cancelled by the user" } };
  int e = br_ssl_engine_last_error(&t->cc.eng);
  if (e >= BR_ERR_RECV_FATAL_ALERT && e < BR_ERR_SEND_FATAL_ALERT) {
    const char *w = "";
    for (unsigned i = 0; i < sizeof alerts / sizeof *alerts; i++) if (alerts[i].code == e - BR_ERR_RECV_FATAL_ALERT) w = alerts[i].text;
    fmt(out, cap, "the phone ended TLS with alert %d (%s)", e - BR_ERR_RECV_FATAL_ALERT, w);
  } else if (e >= BR_ERR_SEND_FATAL_ALERT) fmt(out, cap, "we ended TLS with alert %d", e - BR_ERR_SEND_FATAL_ALERT);
  else if (e) fmt(out, cap, "TLS error %d on our side", e);
  else fmt(out, cap, "TLS was closed%s", tls_ready(t) ? "" : " by the phone");
  return out;
}

const char *tls_cipher(tls *t, char *out, int cap)
{
  br_ssl_session_parameters s;
  br_ssl_engine_get_session_parameters(&t->cc.eng, &s);
  fmt(out, cap, "TLS %d.%d, cipher suite %04x", (s.version >> 8) - 2, (s.version & 0xFF) - 1, s.cipher_suite);
  return out;
}
