#pragma once
#include <cstddef>
#include <cstdint>

// zlib-format (RFC 1950/1951) decompression into a caller-sized buffer: no
// allocation, no dependencies, same code on the 3DS and in host tests.
namespace pif {

// Returns the number of bytes written, or -1 on corrupt input, a bad Adler-32
// or an output larger than out_cap.
long zlib_inflate(const uint8_t* in, size_t in_len, uint8_t* out, size_t out_cap);

// Raw DEFLATE (no zlib header or checksum), as in zip members. Same return values.
long raw_inflate(const uint8_t* in, size_t in_len, uint8_t* out, size_t out_cap);

}  // namespace pif
