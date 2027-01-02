/* SPDX-License-Identifier: MIT — record format, validation and candidate comparison; no I/O. */
#pragma once
#define LEARN_SENSORS 9        /* 0-7 binary signals, 8 fuel level (data only) */
#define LEARN_BINARY 8
#define LEARN_FUEL 8
#define LEARN_KINDS 5
#define LEARN_SCHEMA 2
#define LEARN_MAGIC 0x324e524cU /* "LRN2" */
#define LEARN_MAX 4096U
#define LEARN_CAR_BITS 320U    /* 40 CarSignal bytes */
#define LEARN_BITS 432U        /* 40 CarSignal bytes + 14 extension bytes */
enum { KIND_STATE_A, KIND_STATE_B, KIND_CONFIRM, KIND_RESET, KIND_LEVEL };
struct LearnRecord {
  unsigned magic, sequence;
  unsigned char car[40], ext[14];
  unsigned char sensor, kind, level, extension;
  unsigned char bit_lo, bit_hi, value, reserved[3];
  unsigned checksum;
};
typedef char learn_record_size_check[sizeof(struct LearnRecord) == 76 ? 1 : -1];
static unsigned learn_checksum(const struct LearnRecord *r)
{
  const unsigned char *p = (const unsigned char *)r;
  unsigned h = 2166136261U;
  for (unsigned i = 0; i < sizeof(*r) - sizeof(r->checksum); ++i) h = (h ^ p[i]) * 16777619U;
  return h;
}
static int all_zero(const unsigned char *p, unsigned n)
{
  for (unsigned i = 0; i < n; ++i) if (p[i]) return 0;
  return 1;
}
/* Value of one bit in the combined numbering: 0-319 CarSignal, 320-431 extension. */
static unsigned record_bit(const unsigned char *car, const unsigned char *ext, unsigned bit)
{
  unsigned byte = bit / 8;
  unsigned char v = byte < 40 ? car[byte] : ext[byte - 40];
  return (v >> (bit % 8)) & 1U;
}
static int learn_valid(const struct LearnRecord *r, unsigned sequence)
{
  unsigned bit = r->bit_lo | (unsigned)r->bit_hi << 8;
  int clean = all_zero(r->reserved, 3);
  if (r->magic != LEARN_MAGIC || r->sequence != sequence || r->sensor >= LEARN_SENSORS ||
      r->kind >= LEARN_KINDS || r->extension > 1 || r->level > 101 || r->value > 1 ||
      r->checksum != learn_checksum(r)) return 0;
  if (r->kind == KIND_CONFIRM)
    return r->sensor < LEARN_BINARY && bit < LEARN_BITS && r->level == 101 && !r->extension &&
           all_zero(r->car, 40) && all_zero(r->ext, 14) && clean;
  if (bit || r->value) return 0;
  if (r->kind == KIND_RESET)
    return r->sensor < LEARN_BINARY && r->level == 101 && !r->extension &&
           all_zero(r->car, 40) && all_zero(r->ext, 14) && clean;
  if (r->kind == KIND_LEVEL) return r->sensor == LEARN_FUEL && clean;
  return r->sensor < LEARN_BINARY && r->level == 101 && clean; /* state_a, state_b */
}
/* Bits that differ between two snapshots, without assuming polarity or meaning.
 * The extension bytes are compared only when both snapshots have them. */
static unsigned learn_candidates(const struct LearnRecord *a, const struct LearnRecord *b,
                                 unsigned *out, unsigned cap)
{
  unsigned n = 0, bytes = a->extension && b->extension ? 54 : 40;
  for (unsigned i = 0; i < bytes; ++i) {
    unsigned char x = i < 40 ? a->car[i] : a->ext[i - 40];
    unsigned char y = i < 40 ? b->car[i] : b->ext[i - 40];
    unsigned char mask = (unsigned char)(x ^ y);
    for (unsigned bit = 0; bit < 8; ++bit) if (mask & (1U << bit)) {
      if (n < cap) out[n] = i * 8 + bit;
      ++n;
    }
  }
  return n;
}
