// PC tests: raw DEFLATE via zlib (the ESP32 uses the ROM miniz inflater).
#include <zlib.h>

#include "inflate.h"

bool inflateRaw(const uint8_t* in, size_t inLen, uint8_t* out, size_t outLen) {
  z_stream z{};
  if (inflateInit2(&z, -15) != Z_OK) return false;
  z.next_in = (Bytef*)in;
  z.avail_in = (uInt)inLen;
  z.next_out = out;
  z.avail_out = (uInt)outLen;
  int r = inflate(&z, Z_FINISH);
  inflateEnd(&z);
  return r == Z_STREAM_END && z.total_out == outLen;
}
