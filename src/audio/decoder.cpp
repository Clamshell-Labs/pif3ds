#include "audio/decoder.h"

#include <cstring>
#include <initializer_list>

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#endif
#define MINIMP3_IMPLEMENTATION
#include "third_party/minimp3/minimp3.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

#ifdef __3DS__
#include <tremor/ivorbisfile.h>
#endif

namespace pif::audio {

namespace {

uint32_t le32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | static_cast<uint32_t>(p[3]) << 24; }
uint16_t le16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | p[1] << 8); }

// WAV: PCM (8-bit unsigned, 16- or 24-bit signed) or Microsoft ADPCM, mono or stereo.
class WavDecoder : public Decoder {
 public:
  bool open(const Reader& r) override {
    r_ = r;
    uint8_t h[12];
    if (r.read_at(r.ctx, 0, h, 12) != 12 || std::memcmp(h, "RIFF", 4) || std::memcmp(h + 8, "WAVE", 4)) return false;
    uint32_t pos = 12;
    bool fmt = false;
    while (pos + 8 <= r.size) {
      uint8_t c[8];
      if (r.read_at(r.ctx, pos, c, 8) != 8) return false;
      const uint32_t len = le32(c + 4);
      if (!std::memcmp(c, "fmt ", 4) && len >= 16) {
        uint8_t f[16];
        if (r.read_at(r.ctx, pos + 8, f, 16) != 16) return false;
        const int tag = le16(f), ch = le16(f + 2), bits = le16(f + 14);
        if (ch != 1 && ch != 2) return false;
        if (tag == 2 && bits == 4) {
          adpcm_ = true;
          block_ = le16(f + 12);
          if (block_ <= 7 * ch || block_ > static_cast<int>(sizeof block_buf_)) return false;
        } else if (tag != 1 || (bits != 8 && bits != 16 && bits != 24)) {
          return false;
        }
        channels_ = ch;
        rate_ = static_cast<long>(le32(f + 4));
        bytes_ = bits / 8;
        fmt = true;
      } else if (!std::memcmp(c, "data", 4)) {
        if (!fmt) return false;
        data_ = pos + 8;
        end_ = len > r.size - data_ ? r.size : data_ + len;
        pos_ = data_;
        return rate_ > 0;
      }
      pos += 8 + len + (len & 1);
    }
    return false;
  }

  int read(int16_t* out, int frames) override {
    if (adpcm_) return read_adpcm(out, frames);
    const uint32_t frame = static_cast<uint32_t>(bytes_ * channels_);
    int done = 0;
    uint8_t buf[1536];
    while (done < frames && pos_ + frame <= end_) {
      uint32_t want = static_cast<uint32_t>(frames - done) * frame;
      if (want > sizeof buf / frame * frame) want = sizeof buf / frame * frame;
      if (want > end_ - pos_) want = (end_ - pos_) / frame * frame;
      const size_t got = r_.read_at(r_.ctx, pos_, buf, want) / frame * frame;
      if (got == 0) break;
      pos_ += static_cast<uint32_t>(got);
      const int n = static_cast<int>(got / frame) * channels_;
      int16_t* o = out + done * channels_;
      for (int i = 0; i < n; ++i) {
        const uint8_t* s = buf + i * bytes_;
        if (bytes_ == 1) o[i] = static_cast<int16_t>((s[0] - 128) * 256);
        else if (bytes_ == 2) o[i] = static_cast<int16_t>(le16(s));
        else o[i] = static_cast<int16_t>(le16(s + 1));
      }
      done += static_cast<int>(got / frame);
    }
    return done;
  }

  bool rewind() override {
    pos_ = data_;
    have_ = used_ = 0;
    return true;
  }

 private:
  int read_adpcm(int16_t* out, int frames) {
    int done = 0;
    while (done < frames) {
      if (used_ == have_ && !adpcm_block()) break;
      int n = have_ - used_ < frames - done ? have_ - used_ : frames - done;
      std::memcpy(out + done * channels_, pcm_ + used_ * channels_, static_cast<size_t>(n) * channels_ * 2);
      used_ += n;
      done += n;
    }
    return done;
  }

  // Decodes the next block into pcm_ (Microsoft ADPCM, as in RIFF/WAVE docs).
  bool adpcm_block() {
    static const int kAdapt[16] = {230, 230, 230, 230, 307, 409, 512, 614, 768, 614, 512, 409, 307, 230, 230, 230};
    static const int kCoef[7][2] = {{256, 0}, {512, -256}, {0, 0}, {192, 64}, {240, 0}, {460, -208}, {392, -232}};
    if (pos_ >= end_) return false;
    uint32_t len = static_cast<uint32_t>(block_);
    if (len > end_ - pos_) len = end_ - pos_;
    if (len <= static_cast<uint32_t>(7 * channels_) || r_.read_at(r_.ctx, pos_, block_buf_, len) != len) return false;
    pos_ += len;
    const int ch = channels_;
    int c1[2], c2[2], delta[2], s1[2], s2[2];
    const uint8_t* p = block_buf_;
    for (int c = 0; c < ch; ++c) {
      const int pred = p[c] < 7 ? p[c] : 0;
      c1[c] = kCoef[pred][0];
      c2[c] = kCoef[pred][1];
    }
    p += ch;
    for (int c = 0; c < ch; ++c, p += 2) delta[c] = static_cast<int16_t>(le16(p));
    for (int c = 0; c < ch; ++c, p += 2) s1[c] = static_cast<int16_t>(le16(p));
    for (int c = 0; c < ch; ++c, p += 2) s2[c] = static_cast<int16_t>(le16(p));
    int n = 0;
    for (int c = 0; c < ch; ++c) pcm_[n * ch + c] = static_cast<int16_t>(s2[c]);
    n++;
    for (int c = 0; c < ch; ++c) pcm_[n * ch + c] = static_cast<int16_t>(s1[c]);
    n++;
    int c = 0;
    const int max_frames = static_cast<int>(sizeof pcm_ / sizeof pcm_[0]) / ch;
    for (const uint8_t* end = block_buf_ + len; p < end && n < max_frames; ++p) {
      for (int nib : {*p >> 4, *p & 15}) {
        int pred = (s1[c] * c1[c] + s2[c] * c2[c]) / 256 + (nib >= 8 ? nib - 16 : nib) * delta[c];
        pred = pred < -32768 ? -32768 : pred > 32767 ? 32767 : pred;
        s2[c] = s1[c];
        s1[c] = pred;
        delta[c] = kAdapt[nib] * delta[c] / 256;
        if (delta[c] < 16) delta[c] = 16;
        pcm_[n * ch + c] = static_cast<int16_t>(pred);
        if (++c == ch) {
          c = 0;
          n++;
        }
      }
    }
    have_ = n;
    used_ = 0;
    return n > 0;
  }

  Reader r_;
  bool adpcm_ = false;
  int block_ = 0, have_ = 0, used_ = 0;
  uint8_t block_buf_[4096];
  int16_t pcm_[8192 + 4];
  int bytes_ = 2;
  uint32_t data_ = 0, end_ = 0, pos_ = 0;
};

class Mp3Decoder : public Decoder {
 public:
  bool open(const Reader& r) override {
    r_ = r;
    start_ = 0;
    uint8_t h[10];
    // Skip an ID3v2 tag (minimp3 would scan through it byte by byte).
    if (r.read_at(r.ctx, 0, h, 10) == 10 && !std::memcmp(h, "ID3", 3))
      start_ = 10 + ((h[6] & 0x7F) << 21 | (h[7] & 0x7F) << 14 | (h[8] & 0x7F) << 7 | (h[9] & 0x7F));
    if (!rewind()) return false;
    // Decode up to the first real frame for the format.
    while (avail_ == 0)
      if (!decode_frame()) return false;
    return true;
  }

  int read(int16_t* out, int frames) override {
    int done = 0;
    while (done < frames) {
      if (avail_ == 0 && !decode_frame()) break;
      int n = avail_ < frames - done ? avail_ : frames - done;
      if (frame_ch_ == channels_) {
        std::memcpy(out + done * channels_, pcm_ + used_ * frame_ch_, static_cast<size_t>(n) * channels_ * 2);
      } else {
        for (int i = 0; i < n; ++i) {
          const int16_t* s = pcm_ + (used_ + i) * frame_ch_;
          int16_t* o = out + (done + i) * channels_;
          if (channels_ == 2) o[0] = o[1] = s[0];  // a mono frame in a stereo stream
          else o[0] = static_cast<int16_t>((s[0] + s[1]) / 2);
        }
      }
      used_ += n;
      avail_ -= n;
      done += n;
    }
    return done;
  }

  bool rewind() override {
    mp3dec_init(&dec_);
    pos_ = start_;
    have_ = 0;
    avail_ = used_ = 0;
    return start_ < r_.size;
  }

 private:
  bool decode_frame() {
    for (int tries = 0; tries < 64; ++tries) {
      if (have_ < sizeof in_ / 2 && pos_ < r_.size) {
        const size_t got = r_.read_at(r_.ctx, pos_, in_ + have_, sizeof in_ - have_);
        pos_ += static_cast<uint32_t>(got);
        have_ += got;
      }
      if (have_ == 0) return false;
      mp3dec_frame_info_t info;
      const int samples = mp3dec_decode_frame(&dec_, in_, static_cast<int>(have_), pcm_, &info);
      if (info.frame_bytes <= 0) {
        if (pos_ >= r_.size) return false;
        have_ = 0;  // no frame in the whole buffer: drop it
        continue;
      }
      std::memmove(in_, in_ + info.frame_bytes, have_ - static_cast<size_t>(info.frame_bytes));
      have_ -= static_cast<size_t>(info.frame_bytes);
      if (samples <= 0) continue;
      if (!opened_) {
        channels_ = info.channels == 1 ? 1 : 2;
        rate_ = info.hz;
        opened_ = true;
      }
      frame_ch_ = info.channels == 1 ? 1 : 2;
      avail_ = samples;
      used_ = 0;
      return true;
    }
    return false;
  }

  Reader r_;
  mp3dec_t dec_;
  uint8_t in_[16 * 1024];
  size_t have_ = 0;
  uint32_t start_ = 0, pos_ = 0;
  int16_t pcm_[MINIMP3_MAX_SAMPLES_PER_FRAME];
  int avail_ = 0, used_ = 0, frame_ch_ = 2;
  bool opened_ = false;
};

#ifdef __3DS__
class VorbisDecoder : public Decoder {
 public:
  ~VorbisDecoder() override {
    if (open_) ov_clear(&vf_);
  }
  bool open(const Reader& r) override {
    r_ = r;
    pos_ = 0;
    static const ov_callbacks cb = {cb_read, cb_seek, nullptr, cb_tell};
    if (ov_open_callbacks(this, &vf_, nullptr, 0, cb) != 0) return false;
    open_ = true;
    vorbis_info* vi = ov_info(&vf_, -1);
    channels_ = vi && vi->channels == 1 ? 1 : 2;
    rate_ = vi ? vi->rate : 32000;
    return !vi || vi->channels <= 2;
  }
  int read(int16_t* out, int frames) override {
    const int frame_bytes = 2 * channels_;
    int bytes = 0;
    const int cap = frames * frame_bytes;
    int bitstream = 0;
    while (bytes < cap) {
      const long n = ov_read(&vf_, reinterpret_cast<char*>(out) + bytes, cap - bytes, &bitstream);
      if (n > 0) bytes += static_cast<int>(n);
      else if (n == 0) break;
      // n < 0: a hole in the data; skip it
    }
    return bytes / frame_bytes;
  }
  bool rewind() override { return ov_pcm_seek(&vf_, 0) == 0; }

 private:
  static size_t cb_read(void* ptr, size_t size, size_t nmemb, void* ds) {
    auto* d = static_cast<VorbisDecoder*>(ds);
    if (size == 0 || d->pos_ >= d->r_.size) return 0;
    size_t want = size * nmemb;
    if (want > d->r_.size - d->pos_) want = d->r_.size - d->pos_;
    const size_t got = d->r_.read_at(d->r_.ctx, d->pos_, ptr, want);
    d->pos_ += static_cast<uint32_t>(got);
    return got / size;
  }
  static int cb_seek(void* ds, ogg_int64_t off, int whence) {
    auto* d = static_cast<VorbisDecoder*>(ds);
    ogg_int64_t p = off;
    if (whence == SEEK_CUR) p += d->pos_;
    else if (whence == SEEK_END) p += d->r_.size;
    if (p < 0 || p > d->r_.size) return -1;
    d->pos_ = static_cast<uint32_t>(p);
    return 0;
  }
  static long cb_tell(void* ds) { return static_cast<long>(static_cast<VorbisDecoder*>(ds)->pos_); }

  Reader r_;
  uint32_t pos_ = 0;
  OggVorbis_File vf_;
  bool open_ = false;
};
#endif

}  // namespace

Decoder* make_decoder(Codec c) {
  switch (c) {
    case Codec::Wav: return new WavDecoder;
    case Codec::Mp3: return new Mp3Decoder;
#ifdef __3DS__
    case Codec::Vorbis: return new VorbisDecoder;
#else
    case Codec::Vorbis: return nullptr;
#endif
  }
  return nullptr;
}

bool sniff_codec(const uint8_t* h, size_t n, Codec* out) {
  if (n >= 4 && !std::memcmp(h, "OggS", 4)) *out = Codec::Vorbis;
  else if (n >= 12 && !std::memcmp(h, "RIFF", 4) && !std::memcmp(h + 8, "WAVE", 4)) *out = Codec::Wav;
  else if (n >= 3 && !std::memcmp(h, "ID3", 3)) *out = Codec::Mp3;
  else if (n >= 2 && h[0] == 0xFF && (h[1] & 0xE0) == 0xE0) *out = Codec::Mp3;
  else return false;
  return true;
}

}  // namespace pif::audio
