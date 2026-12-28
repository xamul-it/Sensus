/* SPDX-License-Identifier: MIT — storage and candidate comparison; no I/O. */
#pragma once
#define LEARN_SENSORS 9
#define LEARN_MAGIC 0x314e524cU
#define LEARN_MAX 4096U
struct LearnRecord {
  unsigned magic, sequence;
  unsigned char sensor, phase, level, extension;
  unsigned char car[40], ext[14], reserved[2];
  unsigned checksum;
};
typedef char learn_record_size_check[sizeof(struct LearnRecord) == 72 ? 1 : -1];
static unsigned learn_checksum(const struct LearnRecord *r)
{
  const unsigned char *p = (const unsigned char *)r;
  unsigned h = 2166136261U;
  for (unsigned i = 0; i < sizeof(*r) - sizeof(r->checksum); ++i) h = (h ^ p[i]) * 16777619U;
  return h;
}
static int learn_valid(const struct LearnRecord *r, unsigned sequence, const unsigned char *phase)
{
  if (r->magic != LEARN_MAGIC || r->sequence != sequence || r->sensor >= LEARN_SENSORS ||
      r->level > 101 || r->extension > 1 || r->checksum != learn_checksum(r)) return 0;
  if (r->phase == 3 || r->phase == 5) {
    unsigned bit = r->reserved[0] | (unsigned)r->reserved[1] << 8;
    return phase[r->sensor] == 0 && bit > 0 && bit <= 432 && r->level == 101 && !r->extension;
  }
  if (r->phase == 4) return phase[r->sensor] != 0 && r->level == 101 && !r->extension && !r->reserved[0] && !r->reserved[1];
  return r->phase == phase[r->sensor] && !r->reserved[0] && !r->reserved[1];
}
/* Count bits that changed in both transitions, without assuming polarity or field type.
 * Fuel (sensor 8): compare the two first levels; a third need not return to the first. */
static unsigned learn_candidates(const struct LearnRecord *a, const struct LearnRecord *b,
                                 const struct LearnRecord *c, unsigned *out, unsigned cap)
{
  unsigned count = 0, bytes = a->extension && b->extension && c->extension ? 54 : 40;
  for (unsigned i = 0; i < bytes; ++i) {
    unsigned char x = i < 40 ? a->car[i] : a->ext[i-40];
    unsigned char y = i < 40 ? b->car[i] : b->ext[i-40];
    unsigned char z = i < 40 ? c->car[i] : c->ext[i-40];
    unsigned char mask = (unsigned char)((x ^ y) & (a->sensor == 8 ? 255 : (y ^ z)));
    for (unsigned bit = 0; bit < 8; ++bit) if (mask & (1U << bit)) {
      if (count < cap) out[count] = i * 8 + bit;
      ++count;
    }
  }
  return count;
}
