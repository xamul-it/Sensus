/* Locate the single UTF-16LE ApplicationCategory digit without changing data.
 * Return -1 for malformed input or ambiguous fields. */
#pragma once
static int lab_category_offset(const unsigned char *p, unsigned n)
{
  static const char key[] = "ApplicationCategory";
  unsigned pos = 0, count = 0;
  if (!p || n < 4 || n > 131072 || (n & 1) || p[0] != 0xff || p[1] != 0xfe) return -1;
  for (unsigned i = 2; i + 2 * sizeof key < n; i += 2) {
    if (i > 2 && !(p[i-2] == '\n' && p[i-1] == 0)) continue;
    unsigned k = 0;
    while (k < sizeof key - 1 && p[i + 2*k] == (unsigned char)key[k] && !p[i + 2*k + 1]) k++;
    if (k != sizeof key - 1) continue;
    unsigned j = i + 2*k;
    while (j + 1 < n && !p[j+1] && (p[j] == ' ' || p[j] == '\t')) j += 2;
    if (j + 1 >= n || p[j] != '=' || p[j+1]) continue;
    count++;
    j += 2;
    while (j + 1 < n && !p[j+1] && (p[j] == ' ' || p[j] == '\t')) j += 2;
    if (j + 3 >= n || p[j+1] || p[j] < '0' || p[j] > '3' || p[j+3] ||
        (p[j+2] != '\r' && p[j+2] != '\n' && p[j+2] != ' ' && p[j+2] != '\t')) return -1;
    unsigned end = j + 2;
    while (end + 1 < n && !p[end+1] && (p[end] == ' ' || p[end] == '\t')) end += 2;
    if (end + 1 >= n || p[end+1] || (p[end] != '\r' && p[end] != '\n' && p[end] != ';')) return -1;
    pos = j;
  }
  return count == 1 ? (int)pos : -1;
}
