#include "FsBuf.h"

#include <ctype.h>
#include <stdio.h>

namespace fansetup {

Buf& Buf::addUInt(unsigned long long v) {
  char t[24];
  snprintf(t, sizeof t, "%llu", v);
  return add(t);
}

bool copyText(char* out, size_t outSize, const char* src, size_t len) {
  if (len >= outSize) {
    out[0] = '\0';
    return false;
  }
  memcpy(out, src, len);
  out[len] = '\0';
  return true;
}

void urlEncode(Buf& out, const char* s, size_t len) {
  static const char hex[] = "0123456789ABCDEF";
  for (size_t k = 0; k < len; k++) {
    unsigned char c = (unsigned char)s[k];
    if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
      out.add((char)c);
    } else {
      const char e[3] = {'%', hex[c >> 4], hex[c & 15]};
      out.add(e, 3);
    }
  }
}

void jsonEscape(Buf& out, const char* s, size_t len) {
  for (size_t k = 0; k < len; k++) {
    unsigned char c = (unsigned char)s[k];
    if (c == '"' || c == '\\') {
      out.add('\\');
      out.add((char)c);
    } else if (c < 0x20) {
      char b[8];
      snprintf(b, sizeof b, "\\u%04x", c);
      out.add(b);
    } else {
      out.add((char)c);
    }
  }
}

bool equalsIgnoreCase(const char* a, const char* b) {
  while (*a && *b) {
    if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return false;
    a++;
    b++;
  }
  return *a == *b;
}

}  // namespace fansetup
