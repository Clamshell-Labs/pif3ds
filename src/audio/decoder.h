#pragma once
// Sound decoders behind one interface: Ogg Vorbis (Tremor, 3DS only), MP3
// (minimp3) and PCM WAV. They read a sound's bytes through a Reader, so the
// same code serves a range of audio.pak on the SD card and a buffer in tests.
#include <cstddef>
#include <cstdint>

#include "audio/pack.h"

namespace pif::audio {

// Positional reads from one sound's bytes.
struct Reader {
  void* ctx = nullptr;
  uint32_t size = 0;
  // Reads up to n bytes at pos; returns the count read.
  size_t (*read_at)(void* ctx, uint32_t pos, void* dst, size_t n) = nullptr;
};

class Decoder {
 public:
  virtual ~Decoder() = default;
  virtual bool open(const Reader& r) = 0;
  // Interleaved signed 16-bit frames into out; returns frames written, 0 at the end.
  virtual int read(int16_t* out, int frames) = 0;
  virtual bool rewind() = 0;
  int channels() const { return channels_; }  // 1 or 2
  long rate() const { return rate_; }

 protected:
  int channels_ = 2;
  long rate_ = 32000;
};

// nullptr if the codec isn't built in (Vorbis on the host).
Decoder* make_decoder(Codec c);

// What a file holds, from its first bytes; false if none of the three.
bool sniff_codec(const uint8_t* head, size_t n, Codec* out);

}  // namespace pif::audio
