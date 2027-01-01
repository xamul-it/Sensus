/* tls.h - the TLS 1.2 client the connection is encrypted with, and the identity it shows (BearSSL) */
#pragma once
#include "util.h"
#include "bearssl.h"
#ifdef __cplusplus
extern "C" {
#endif

/* ---- who we say we are: a certificate (chain) and its private key ---- */
#define ID_CERTS 4
#define ID_ROOM 8192
typedef struct {
  br_x509_certificate chain[ID_CERTS];
  int count;
  int key_type;                                        /* BR_KEYTYPE_RSA or BR_KEYTYPE_EC, 0: none */
  int issuer_type;                                     /* the kind of key that signed the certificate */
  br_rsa_private_key rsa;
  br_ec_private_key ec;
  int used;
  u8 store[ID_ROOM];                                   /* what the pointers above point into */
} identity;

/* from the text of two PEM files; 0 ok, else `why` says what is wrong */
int id_load(identity *id, const u8 *cert_pem, u32 cert_n, const u8 *key_pem, u32 key_n, char *why, int cap);
#define ID_CERT_MOST 4096
/* the key in a certificate, also in one whose dates have a time zone; 0: it cannot be read */
const br_x509_pkey *id_read(br_x509_decoder_context *x, const u8 *der, u32 n, void (*subject)(void *, const void *, size_t), void *ctx);
/* makes an RSA key of 2048 bits and a certificate signed with itself, as PEM texts; 0 ok. Takes seconds. */
int id_make(const u8 seed[32], const char *name, char *cert_pem, int cert_cap, char *key_pem, int key_cap);

/* ---- the connection ---- */
typedef struct tls tls;
struct tls {
  br_ssl_client_context cc;
  br_x509_minimal_context unused;
  u8 in[BR_SSL_BUFSIZE_INPUT], out[BR_SSL_BUFSIZE_OUTPUT];
  void (*log)(void *ctx, const char *text);
  void *ctx;
  /* the phone's certificate: taken as it is, and written to the log */
  const br_x509_class *check;
  br_x509_decoder_context first;
  int certs;
  u32 cert_len;
  u8 cert[ID_CERT_MOST];
  char subject[200];
  int subject_n;
  /* our own: BearSSL's handler with a log around it */
  const br_ssl_client_certificate_class *show;
  const br_ssl_client_certificate_class **inner;
  int asked, issuers, issuer_n;
  char issuer[200];
};
void tls_start(tls *t, const identity *id, const u8 seed[32], void (*log)(void *, const char *), void *ctx);
/* what is to be sent now is handed to `send`; what has been decrypted, to `got`. 0 ok, else the connection is over: tls_error */
int tls_push(tls *t, const u8 *p, u32 n, void (*send)(void *, const u8 *, u32), void (*got)(void *, const u8 *, u32));
int tls_ready(tls *t);                                 /* the handshake is done */
int tls_encrypt(tls *t, const u8 *p, u32 n, u8 *out, u32 cap); /* bytes, or -1 */
const char *tls_error(tls *t, char *out, int cap);
const char *tls_cipher(tls *t, char *out, int cap);
#ifdef __cplusplus
}
#endif
