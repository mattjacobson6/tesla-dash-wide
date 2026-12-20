// Host shim: strlcpy is a BSD/newlib function the firmware uses; MinGW's libc lacks it.
#pragma once
#include <string.h>
static inline size_t strlcpy(char *d, const char *s, size_t n) {
  size_t l = strlen(s);
  if (n) { size_t c = l >= n ? n - 1 : l; memcpy(d, s, c); d[c] = 0; }
  return l;
}
