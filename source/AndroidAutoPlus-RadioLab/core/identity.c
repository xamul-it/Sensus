/* identity.c - our certificate and key: read from PEM files, or made here.
 *
 * What a phone wants to see is a certificate issued by the authority behind Android Auto, which only makers of licensed units
 * get. None is included. The one made here is signed by itself. */
#include "tls.h"

/* ---- a certificate whose dates have a time zone ("...-0700" instead of "...Z") ----
 * Those of the authority behind Android Auto are written like that, on units and on phones. X.509 does not allow it and BearSSL
 * refuses them (Mbed TLS as well, as the author of Hyundai-Gen15-AA-Mod found). Nothing here depends on the dates: only the key in
 * the certificate is wanted. So a copy with plain dates is read; what is sent to the phone stays as it was. */
static int head_of(const u8 *p, int n, int *len)       /* the bytes of tag and length, 0: not a proper one */
{
  if (n < 2) return 0;
  if (p[1] < 0x80) { *len = p[1]; return *len + 2 <= n ? 2 : 0; }
  if (p[1] == 0x81 && n >= 3) { *len = p[2]; return *len + 3 <= n ? 3 : 0; }
  if (p[1] == 0x82 && n >= 4) { *len = p[2] << 8 | p[3]; return *len + 4 <= n ? 4 : 0; }
  return 0;
}

static int plain_dates(const u8 *in, int n, u8 *out)   /* the length of the copy, 0: nothing to change, or not understood */
{
  int whole, tbs, len, h = head_of(in, n, &whole), at, o;
  if (h != 4 || in[0] != 0x30) return 0;
  at = h;
  h = head_of(in + at, n - at, &tbs);
  if (h != 4 || in[at] != 0x30) return 0;
  at += h;
  if (at < n && in[at] == 0xA0) { if (!(h = head_of(in + at, n - at, &len))) return 0; at += h + len; }
  for (int i = 0; i < 3; i++) { if (!(h = head_of(in + at, n - at, &len))) return 0; at += h + len; }     /* number, algorithm, issuer */
  if (!(h = head_of(in + at, n - at, &len)) || in[at] != 0x30 || h != 2) return 0;
  const int dates = at, end = at + 2 + len;
  memcpy(out, in, (size_t)dates + 2);
  o = at = dates + 2;
  while (at < end) {
    int most = in[at] == 0x17 ? 13 : in[at] == 0x18 ? 15 : 0;
    if (!most || !(h = head_of(in + at, end - at, &len)) || h != 2 || len < most) return 0;
    out[o] = in[at]; out[o + 1] = (u8)most;
    memcpy(out + o + 2, in + at + 2, (size_t)most);
    out[o + 1 + most] = 'Z';
    o += 2 + most; at += 2 + len;
  }
  const int less = at - o;
  if (!less || whole - less < 256 || tbs - less < 256) return 0;
  out[dates + 1] = (u8)(o - dates - 2);
  memcpy(out + o, in + at, (size_t)(n - at));
  whole -= less; tbs -= less;
  out[2] = (u8)(whole >> 8); out[3] = (u8)whole; out[6] = (u8)(tbs >> 8); out[7] = (u8)tbs;
  return n - less;
}

const br_x509_pkey *id_read(br_x509_decoder_context *x, const u8 *der, u32 n, void (*subject)(void *, const void *, size_t), void *ctx)
{
  static u8 copy[ID_CERT_MOST];
  int k = n <= ID_CERT_MOST ? plain_dates(der, (int)n, copy) : 0;
  br_x509_decoder_init(x, subject, ctx);
  br_x509_decoder_push(x, k ? copy : der, k ? (size_t)k : (size_t)n);
  return br_x509_decoder_get_pkey(x);
}

/* ---- reading ---- */
typedef struct { u8 *b; int n, cap, over; } sink;
static void sink_put(void *ctx, const void *p, size_t n)
{
  sink *s = ctx;
  if (s->n + (int)n > s->cap) { s->over = 1; return; }
  memcpy(s->b + s->n, p, n);
  s->n += (int)n;
}

/* goes through the objects of a PEM file; the data of each is put into the room of id */
static int each_object(identity *id, const u8 *pem, u32 n, int (*fn)(identity *, const char *name, u8 *der, int len, char *why, int cap), char *why, int cap)
{
  br_pem_decoder_context pc;
  char name[80] = "";
  sink s = { 0, 0, 0, 0 };
  int inside = 0, objects = 0, nl = 0;
  br_pem_decoder_init(&pc);
  while (n || !nl) {
    static const u8 end[1] = { '\n' };
    size_t k = n ? br_pem_decoder_push(&pc, pem, n) : br_pem_decoder_push(&pc, end, 1);
    if (n) { pem += k; n -= (u32)k; } else if (k) nl = 1;
    switch (br_pem_decoder_event(&pc)) {
    case BR_PEM_BEGIN_OBJ: {
      const char *x = br_pem_decoder_name(&pc);
      int i = 0;
      for (; x[i] && i < 79; i++) name[i] = x[i];
      while (i && (name[i - 1] == '-' || name[i - 1] == '\r' || name[i - 1] == ' ')) i--;     /* left there when lines end the Windows way */
      name[i] = 0;
      s.b = id->store + id->used; s.n = 0; s.cap = ID_ROOM - id->used; s.over = 0;
      br_pem_decoder_setdest(&pc, sink_put, &s);
      inside = 1;
      break;
    }
    case BR_PEM_END_OBJ:
      if (!inside) break;
      inside = 0;
      if (s.over) { fmt(why, cap, "it is too large"); return -1; }
      id->used += (s.n + 7) & ~7;
      if (id->used > ID_ROOM) id->used = ID_ROOM;
      if (fn(id, name, s.b, s.n, why, cap) < 0) return -1;
      objects++;
      break;
    case BR_PEM_ERROR: fmt(why, cap, "it is not a proper PEM file"); return -1;
    }
  }
  return objects;
}

static int take_cert(identity *id, const char *name, u8 *der, int len, char *why, int cap)
{
  if (!str_eq(name, "CERTIFICATE") && !str_eq(name, "X509 CERTIFICATE")) return 0;
  if (id->count == ID_CERTS) { fmt(why, cap, "more than %d certificates", ID_CERTS); return -1; }
  id->chain[id->count].data = der;
  id->chain[id->count++].data_len = (size_t)len;
  return 0;
}

static u8 *keep(identity *id, const u8 *p, size_t n)
{
  u8 *to = id->store + id->used;
  if (id->used + (int)n > ID_ROOM) return 0;
  memcpy(to, p, n);
  id->used += ((int)n + 7) & ~7;
  if (id->used > ID_ROOM) id->used = ID_ROOM;
  return to;
}

static int take_key(identity *id, const char *name, u8 *der, int len, char *why, int cap)
{
  static br_skey_decoder_context dc;
  if (!str_eq(name, "PRIVATE KEY") && !str_eq(name, "RSA PRIVATE KEY") && !str_eq(name, "EC PRIVATE KEY")) return 0;
  br_skey_decoder_init(&dc);
  br_skey_decoder_push(&dc, der, (size_t)len);
  int e = br_skey_decoder_last_error(&dc);
  if (e) { fmt(why, cap, "the key cannot be read, error %d", e); return -1; }
  const br_rsa_private_key *r = br_skey_decoder_get_rsa(&dc);
  const br_ec_private_key *c = br_skey_decoder_get_ec(&dc);
  if (r) {
    id->rsa = *r;
    if (!(id->rsa.p = keep(id, r->p, r->plen)) || !(id->rsa.q = keep(id, r->q, r->qlen)) || !(id->rsa.dp = keep(id, r->dp, r->dplen)) ||
        !(id->rsa.dq = keep(id, r->dq, r->dqlen)) || !(id->rsa.iq = keep(id, r->iq, r->iqlen))) { fmt(why, cap, "it is too large"); return -1; }
    id->key_type = BR_KEYTYPE_RSA;
  } else if (c) {
    id->ec = *c;
    if (!(id->ec.x = keep(id, c->x, c->xlen))) { fmt(why, cap, "it is too large"); return -1; }
    id->key_type = BR_KEYTYPE_EC;
  }
  return 0;
}

int id_load(identity *id, const u8 *cert, u32 cert_n, const u8 *key, u32 key_n, char *why, int cap)
{
  static br_x509_decoder_context x;
  char w[120] = "";
  memset(id, 0, sizeof *id);
  int e = each_object(id, cert, cert_n, take_cert, w, sizeof w);
  if (e < 0 || !id->count) { fmt(why, cap, "the certificate file: %s", *w ? w : "no certificate in it"); id->key_type = 0; return -1; }
  e = each_object(id, key, key_n, take_key, w, sizeof w);
  if (e < 0 || !id->key_type) { fmt(why, cap, "the key file: %s", *w ? w : "no key in it (or one with a password)"); id->key_type = 0; return -1; }
  const br_x509_pkey *k = id_read(&x, id->chain[0].data, (u32)id->chain[0].data_len, 0, 0);
  if (!k) { fmt(why, cap, "the certificate cannot be read, error %d", br_x509_decoder_last_error(&x)); id->key_type = 0; return -1; }
  if (k->key_type != id->key_type) { fmt(why, cap, "the key does not belong to the certificate"); id->key_type = 0; return -1; }
  if (k->key_type == BR_KEYTYPE_RSA) {
    /* the certificate's modulus must be the key's */
    static u8 m[1024];
    size_t n = br_rsa_compute_modulus_get_default()(m, &id->rsa), z = 0, y = 0;
    while (z < k->key.rsa.nlen && !k->key.rsa.n[z]) z++;
    while (y < n && !m[y]) y++;
    if (k->key.rsa.nlen - z != n - y || memcmp(k->key.rsa.n + z, m + y, n - y)) { fmt(why, cap, "the key does not belong to the certificate"); id->key_type = 0; return -1; }
  }
  id->issuer_type = br_x509_decoder_get_signer_key_type(&x);
  return 0;
}

/* ---- making one ---- */
typedef struct { u8 *b; int n; } der;                  /* written from the end to the front: lengths are known by then */
static void d_raw(der *d, const void *p, int n) { d->n -= n; memcpy(d->b + d->n, p, (size_t)n); }
static void d_byte(der *d, int c) { d->b[--d->n] = (u8)c; }
static void d_head(der *d, int tag, int end)
{
  int len = end - d->n;
  if (len < 128) d_byte(d, len);
  else if (len < 256) { d_byte(d, len); d_byte(d, 0x81); }
  else { d_byte(d, len & 0xFF); d_byte(d, len >> 8); d_byte(d, 0x82); }
  d_byte(d, tag);
}
static void d_number(der *d, const u8 *p, int n)
{
  int end = d->n;
  while (n > 1 && !*p) p++, n--;
  d_raw(d, p, n);
  if (*p & 0x80) d_byte(d, 0);
  d_head(d, 0x02, end);
}
static const u8 oid_sha256rsa[] = { 0x30, 13, 6, 9, 0x2A, 0x86, 0x48, 0x86, 0xF7, 0x0D, 1, 1, 11, 5, 0 };
static const u8 oid_rsa[] = { 0x30, 13, 6, 9, 0x2A, 0x86, 0x48, 0x86, 0xF7, 0x0D, 1, 1, 1, 5, 0 };
static void d_name(der *d, const char *name)
{
  int end = d->n;
  static const u8 cn[] = { 6, 3, 0x55, 4, 3 };
  d_raw(d, name, (int)strlen(name));
  d_head(d, 0x0C, end);
  d_raw(d, cn, sizeof cn);
  d_head(d, 0x30, end);
  d_head(d, 0x31, end);
  d_head(d, 0x30, end);
}

int id_make(const u8 seed[32], const char *name, char *cert_pem, int cert_cap, char *key_pem, int key_cap)
{
  static u8 kb[BR_RSA_KBUF_PRIV_SIZE(2048)], pb[BR_RSA_KBUF_PUB_SIZE(2048)], buf[4096], secret[300], sig[256], hash[32];
  static br_hmac_drbg_context rng;
  static br_sha256_context h;
  static const unsigned char hash_oid[] = { 9, 0x60, 0x86, 0x48, 1, 0x65, 3, 4, 2, 1 };
  br_rsa_private_key sk;
  br_rsa_public_key pk;
  br_hmac_drbg_init(&rng, &br_sha256_vtable, seed, 32);
  if (!br_rsa_keygen_get_default()(&rng.vtable, &sk, kb, &pk, pb, 2048, 65537)) return -1;
  size_t dn = br_rsa_compute_privexp_get_default()(secret, &sk, 65537);
  if (!dn || dn > sizeof secret) return -1;
  int kn = (int)br_encode_rsa_raw_der(0, &sk, &pk, secret, dn);
  if (kn <= 0 || kn > (int)sizeof buf || (int)br_pem_encode(0, 0, (size_t)kn, "RSA PRIVATE KEY", 0) >= key_cap) return -1;
  br_encode_rsa_raw_der(buf, &sk, &pk, secret, dn);
  key_pem[br_pem_encode(key_pem, buf, (size_t)kn, "RSA PRIVATE KEY", 0)] = 0;

  /* the certificate: version 3, serial, algorithm, issuer, validity, subject, key */
  der d = { buf, 3000 };
  const int end = d.n;
  d_number(&d, pk.e, (int)pk.elen);
  d_number(&d, pk.n, (int)pk.nlen);
  d_head(&d, 0x30, end);
  d_byte(&d, 0);
  d_head(&d, 0x03, end);
  d_raw(&d, oid_rsa, sizeof oid_rsa);
  d_head(&d, 0x30, end);
  d_name(&d, name);
  int e = d.n;
  d_raw(&d, "\x17\x0D" "491231235959Z", 15);
  d_raw(&d, "\x17\x0D" "150101000000Z", 15);           /* old enough for a car that has lost its date */
  d_head(&d, 0x30, e);
  d_name(&d, name);
  d_raw(&d, oid_sha256rsa, sizeof oid_sha256rsa);
  d_number(&d, seed, 8);
  d_raw(&d, "\xA0\x03\x02\x01\x02", 5);
  d_head(&d, 0x30, end);
  int tbs = d.n;
  br_sha256_init(&h);
  br_sha256_update(&h, buf + tbs, (size_t)(end - tbs));
  br_sha256_out(&h, hash);
  if (!br_rsa_pkcs1_sign_get_default()(hash_oid, hash, 32, &sk, sig)) return -1;
  /* the signature goes behind, so the whole is moved forward by hand */
  static u8 out[4096];
  der c = { out, sizeof out };
  const int cend = c.n;
  d_raw(&c, sig, 256);
  d_byte(&c, 0);
  d_head(&c, 0x03, cend);
  d_raw(&c, oid_sha256rsa, sizeof oid_sha256rsa);
  d_raw(&c, buf + tbs, end - tbs);
  d_head(&c, 0x30, cend);
  if ((int)br_pem_encode(0, 0, (size_t)(cend - c.n), "CERTIFICATE", 0) >= cert_cap) return -1;
  cert_pem[br_pem_encode(cert_pem, out + c.n, (size_t)(cend - c.n), "CERTIFICATE", 0)] = 0;
  return 0;
}
