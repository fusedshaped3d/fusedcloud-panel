#pragma once
#include <cstddef>
#include <cstdint>
// Raw DEFLATE (zip method 8) into a buffer of known size.
bool inflateRaw(const uint8_t* in, size_t inLen, uint8_t* out, size_t outLen);
