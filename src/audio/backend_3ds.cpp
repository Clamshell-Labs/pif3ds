#ifdef __3DS__
#include "audio/backend_3ds.h"
#include "audio/decoder.h"

#include <3ds.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace pif::audio {

namespace {

constexpr int kMusicChannel = 0, kJingleChannel = 1, kFirstSeChannel = 2, kSeChannels = 6, kAmbientChannel = 8;
constexpr int kBufs = 4, kBufFrames = 4096;
constexpr int kSeCache = 12;
constexpr uint32_t kMaxSeBytes = 1024 * 1024;  // decoded PCM per SE

char g_path[160];

// A sub-range of audio.pak, read through the decoders' Reader.
struct Source {
  std::FILE* f = nullptr;
  uint32_t base = 0;
};

size_t src_read_at(void* ctx, uint32_t pos, void* dst, size_t n) {
  auto* s = static_cast<Source*>(ctx);
  if (std::fseek(s->f, static_cast<long>(s->base + pos), SEEK_SET) != 0) return 0;
  return std::fread(dst, 1, n, s->f);
}

// Opens the sound's decoder; nullptr (and nothing left open) on failure.
Decoder* open_sound(const Sound& snd, Source* src) {
  src->f = std::fopen(g_path, "rb");
  if (!src->f) return nullptr;
  src->base = snd.offset;
  Decoder* d = make_decoder(snd.codec);
  Reader r;
  r.ctx = src;
  r.size = snd.size;
  r.read_at = src_read_at;
  if (!d || !d->open(r)) {
    delete d;
    std::fclose(src->f);
    src->f = nullptr;
    return nullptr;
  }
  return d;
}

void close_sound(Decoder*& d, Source* src) {
  delete d;
  d = nullptr;
  if (src->f) std::fclose(src->f);
  src->f = nullptr;
}

void set_mix(int ch, int volume) {
  float mix[12] = {};
  mix[0] = mix[1] = static_cast<float>(volume) / 100.0f;
  ndspChnSetMix(ch, mix);
}

// One streamed channel (music or ME). The main thread posts requests under
// the lock; the worker thread opens, decodes and closes.
struct Stream {
  int channel = 0;
  bool loop = false;
  // Requests (main thread -> worker), under g_lock.
  bool req_open = false, req_stop = false;
  Sound req_sound;
  int req_pitch = 100, req_volume = 100;
  // Worker state.
  bool open = false, eof = false;
  Source src;
  Decoder* dec = nullptr;
  int channels = 2;
  long rate = 32000;
  int16_t* pcm = nullptr;  // kBufs * kBufFrames * 2 samples, linear memory
  ndspWaveBuf bufs[kBufs];
  // Shared flag: true while something is queued or decoding.
  volatile bool playing = false;
};

Stream g_music, g_jingle;
LightLock g_lock;
Thread g_thread = nullptr;
volatile bool g_quit = false;
LightEvent g_wake;

// Music fade, on the main thread.
int g_fade_total = 0, g_fade_left = 0, g_music_volume = 100;

void close_stream(Stream& s) {
  ndspChnWaveBufClear(s.channel);
  if (s.open) close_sound(s.dec, &s.src);
  s.open = false;
  s.eof = false;
  for (auto& b : s.bufs) b.status = NDSP_WBUF_FREE;
}

// Decodes into buffer i and queues it; false at the end of a non-looping stream.
bool fill(Stream& s, int i) {
  ndspWaveBuf& b = s.bufs[i];
  int16_t* out = s.pcm + i * kBufFrames * 2;
  const int frame_bytes = 2 * s.channels;
  int frames = 0;
  int restarts = 0;
  while (frames < kBufFrames) {
    const int n = s.dec->read(out + frames * s.channels, kBufFrames - frames);
    if (n > 0) {
      frames += n;
      continue;
    }
    if (!s.loop || ++restarts > 1 || !s.dec->rewind()) {
      s.eof = true;
      break;
    }
  }
  const int bytes = frames * frame_bytes;
  if (bytes <= 0) return false;
  std::memset(&b, 0, sizeof b);
  b.data_vaddr = out;
  b.nsamples = static_cast<uint32_t>(bytes / frame_bytes);
  DSP_FlushDataCache(out, static_cast<uint32_t>(bytes));
  ndspChnWaveBufAdd(s.channel, &b);
  return true;
}

void start_stream(Stream& s) {
  close_stream(s);
  s.dec = open_sound(s.req_sound, &s.src);
  if (!s.dec) {
    s.playing = false;
    return;
  }
  s.channels = s.dec->channels();
  s.rate = s.dec->rate();
  s.open = true;
  ndspChnReset(s.channel);
  ndspChnSetInterp(s.channel, NDSP_INTERP_LINEAR);
  ndspChnSetFormat(s.channel, s.channels == 1 ? NDSP_FORMAT_MONO_PCM16 : NDSP_FORMAT_STEREO_PCM16);
  ndspChnSetRate(s.channel, static_cast<float>(s.rate) * static_cast<float>(s.req_pitch) / 100.0f);
  set_mix(s.channel, s.req_volume);
  for (int i = 0; i < kBufs && !s.eof; ++i) fill(s, i);
}

void service(Stream& s) {
  LightLock_Lock(&g_lock);
  const bool stop = s.req_stop, open = s.req_open;
  s.req_stop = s.req_open = false;
  LightLock_Unlock(&g_lock);
  if (stop) {
    close_stream(s);
    s.playing = false;
  }
  if (open) start_stream(s);
  if (!s.open) return;
  bool queued = false;
  for (int i = 0; i < kBufs; ++i) {
    ndspWaveBuf& b = s.bufs[i];
    if (b.status == NDSP_WBUF_QUEUED || b.status == NDSP_WBUF_PLAYING) {
      queued = true;
      continue;
    }
    if (!s.eof && fill(s, i)) queued = true;
  }
  if (!queued && s.eof) {
    close_stream(s);
    s.playing = false;
  }
}

void worker(void*) {
  while (!g_quit) {
    service(g_music);
    service(g_jingle);
    LightEvent_WaitTimeout(&g_wake, 10 * 1000 * 1000LL);  // ndsp frame callback or 10 ms
  }
}

void on_ndsp_frame(void*) { LightEvent_Signal(&g_wake); }

void post_open(Stream& s, const Sound& snd, int volume, int pitch, bool loop) {
  LightLock_Lock(&g_lock);
  s.req_sound = snd;
  s.req_volume = volume;
  s.req_pitch = pitch;
  s.req_open = true;
  s.req_stop = false;
  s.loop = loop;
  s.playing = true;
  LightLock_Unlock(&g_lock);
  LightEvent_Signal(&g_wake);
}

void post_stop(Stream& s) {
  LightLock_Lock(&g_lock);
  s.req_open = false;
  s.req_stop = true;
  LightLock_Unlock(&g_lock);
  LightEvent_Signal(&g_wake);
}

// Decoded SEs, least recently used first out.
struct SeEntry {
  uint32_t key = 0;
  int16_t* pcm = nullptr;
  uint32_t frames = 0;
  int channels = 1;
  long rate = 22050;
  uint32_t used = 0;
};
SeEntry g_se[kSeCache];
ndspWaveBuf g_se_buf[kSeChannels];
const SeEntry* g_se_on[kSeChannels];
int g_next_se = 0;
uint32_t g_se_clock = 0;
// The background sound: decoded like an SE, on repeat.
SeEntry g_ambient;
ndspWaveBuf g_ambient_buf;
int g_ambient_total = 0, g_ambient_left = 0, g_ambient_volume = 100;

void ambient_end() {
  ndspChnWaveBufClear(kAmbientChannel);
  g_ambient_left = 0;
}

void se_release(SeEntry& e) {
  for (int c = 0; c < kSeChannels; ++c)
    if (g_se_on[c] == &e) {
      ndspChnWaveBufClear(kFirstSeChannel + c);
      g_se_on[c] = nullptr;
    }
  if (e.pcm) linearFree(e.pcm);
  e = SeEntry{};
}

bool se_decode(const Sound& snd, SeEntry* slot);

SeEntry* se_load(const Sound& snd) {
  SeEntry* slot = &g_se[0];
  for (auto& e : g_se) {
    if (e.key == snd.key && e.pcm) {
      e.used = ++g_se_clock;
      return &e;
    }
    if (e.used < slot->used) slot = &e;
  }
  se_release(*slot);
  return se_decode(snd, slot) ? slot : nullptr;
}

bool se_decode(const Sound& snd, SeEntry* slot) {
  Source src;
  Decoder* d = open_sound(snd, &src);
  if (!d) return false;
  const int ch = d->channels();
  // Decode into a scratch buffer (length unknown up front for MP3), then copy
  // the result into linear memory for the DSP.
  const uint32_t cap_frames = kMaxSeBytes / (2u * ch);
  auto* tmp = static_cast<int16_t*>(std::malloc(kMaxSeBytes));
  uint32_t frames = 0;
  while (tmp && frames < cap_frames) {
    const int n = d->read(tmp + frames * ch, static_cast<int>(cap_frames - frames < 4096 ? cap_frames - frames : 4096));
    if (n <= 0) break;
    frames += static_cast<uint32_t>(n);
  }
  slot->rate = d->rate();
  close_sound(d, &src);
  const uint32_t got = frames * 2u * ch;
  auto* pcm = got ? static_cast<int16_t*>(linearAlloc(got)) : nullptr;
  if (pcm) std::memcpy(pcm, tmp, got);
  std::free(tmp);
  if (!pcm || got == 0) {
    if (pcm) linearFree(pcm);
    return false;
  }
  DSP_FlushDataCache(pcm, got);
  slot->key = snd.key;
  slot->pcm = pcm;
  slot->channels = ch;
  slot->frames = got / (2u * ch);
  slot->used = ++g_se_clock;
  return true;
}

}  // namespace

bool Backend3ds::init(const char* pack_path) {
  if (ok_) return true;
  if (R_FAILED(ndspInit())) return false;
  std::snprintf(g_path, sizeof g_path, "%s", pack_path);
  ndspSetOutputMode(NDSP_OUTPUT_STEREO);
  LightLock_Init(&g_lock);
  LightEvent_Init(&g_wake, RESET_ONESHOT);
  Stream* streams[] = {&g_music, &g_jingle};
  const int channels[] = {kMusicChannel, kJingleChannel};
  for (int i = 0; i < 2; ++i) {
    Stream& s = *streams[i];
    s.channel = channels[i];
    s.pcm = static_cast<int16_t*>(linearAlloc(kBufs * kBufFrames * 2 * sizeof(int16_t)));
    if (!s.pcm) {
      shutdown();
      return false;
    }
  }
  ndspSetCallback(on_ndsp_frame, nullptr);
  s32 prio = 0x30;
  svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
  g_quit = false;
  g_thread = threadCreate(worker, nullptr, 64 * 1024, prio > 0x18 ? prio - 1 : prio, -2, false);
  if (!g_thread) {
    shutdown();
    return false;
  }
  ok_ = true;
  return true;
}

void Backend3ds::shutdown() {
  if (g_thread) {
    g_quit = true;
    LightEvent_Signal(&g_wake);
    threadJoin(g_thread, U64_MAX);
    threadFree(g_thread);
    g_thread = nullptr;
  }
  if (g_music.pcm || g_jingle.pcm || ok_) {
    close_stream(g_music);
    close_stream(g_jingle);
    for (auto& e : g_se) se_release(e);
    ambient_end();
    if (g_ambient.pcm) linearFree(g_ambient.pcm);
    g_ambient = SeEntry{};
    ndspSetCallback(nullptr, nullptr);
    ndspExit();
  }
  if (g_music.pcm) linearFree(g_music.pcm);
  if (g_jingle.pcm) linearFree(g_jingle.pcm);
  g_music.pcm = g_jingle.pcm = nullptr;
  ok_ = false;
}

void Backend3ds::music_play(const Sound& s, int volume, int pitch) {
  if (!ok_) return;
  g_fade_left = 0;
  g_music_volume = volume;
  ndspChnSetPaused(kMusicChannel, false);
  post_open(g_music, s, volume, pitch, true);
}

void Backend3ds::music_stop(int fade_frames) {
  if (!ok_) return;
  if (fade_frames <= 0) {
    g_fade_left = 0;
    post_stop(g_music);
    return;
  }
  g_fade_total = g_fade_left = fade_frames;
}

void Backend3ds::music_pause(bool paused) {
  if (ok_) ndspChnSetPaused(kMusicChannel, paused);
}

void Backend3ds::music_volume(int volume) {
  if (!ok_) return;
  g_music_volume = volume;
  if (g_fade_left == 0) set_mix(kMusicChannel, volume);
}

void Backend3ds::jingle_play(const Sound& s, int volume, int pitch) {
  if (ok_) post_open(g_jingle, s, volume, pitch, false);
}

void Backend3ds::jingle_stop() {
  if (ok_) post_stop(g_jingle);
}

bool Backend3ds::jingle_playing() const { return ok_ && g_jingle.playing; }

void Backend3ds::se_play(const Sound& s, int volume, int pitch) {
  if (!ok_) return;
  SeEntry* e = se_load(s);
  if (!e) return;
  const int c = g_next_se;
  g_next_se = (g_next_se + 1) % kSeChannels;
  const int ch = kFirstSeChannel + c;
  ndspChnWaveBufClear(ch);
  ndspChnReset(ch);
  ndspChnSetInterp(ch, NDSP_INTERP_LINEAR);
  ndspChnSetFormat(ch, e->channels == 1 ? NDSP_FORMAT_MONO_PCM16 : NDSP_FORMAT_STEREO_PCM16);
  ndspChnSetRate(ch, static_cast<float>(e->rate) * static_cast<float>(pitch) / 100.0f);
  set_mix(ch, volume);
  ndspWaveBuf& b = g_se_buf[c];
  std::memset(&b, 0, sizeof b);
  b.data_vaddr = e->pcm;
  b.nsamples = e->frames;
  g_se_on[c] = e;
  ndspChnWaveBufAdd(ch, &b);
}

void Backend3ds::se_stop() {
  if (!ok_) return;
  for (int c = 0; c < kSeChannels; ++c) ndspChnWaveBufClear(kFirstSeChannel + c);
}

void Backend3ds::ambient_play(const Sound& s, int volume, int pitch) {
  if (!ok_) return;
  ambient_end();
  g_ambient_volume = volume;
  if (g_ambient.key != s.key || !g_ambient.pcm) {
    if (g_ambient.pcm) linearFree(g_ambient.pcm);
    g_ambient = SeEntry{};
    if (!se_decode(s, &g_ambient)) return;
  }
  ndspChnReset(kAmbientChannel);
  ndspChnSetInterp(kAmbientChannel, NDSP_INTERP_LINEAR);
  ndspChnSetFormat(kAmbientChannel, g_ambient.channels == 1 ? NDSP_FORMAT_MONO_PCM16 : NDSP_FORMAT_STEREO_PCM16);
  ndspChnSetRate(kAmbientChannel, static_cast<float>(g_ambient.rate) * static_cast<float>(pitch) / 100.0f);
  set_mix(kAmbientChannel, volume);
  std::memset(&g_ambient_buf, 0, sizeof g_ambient_buf);
  g_ambient_buf.data_vaddr = g_ambient.pcm;
  g_ambient_buf.nsamples = g_ambient.frames;
  g_ambient_buf.looping = true;
  ndspChnWaveBufAdd(kAmbientChannel, &g_ambient_buf);
}

void Backend3ds::ambient_stop(int fade_frames) {
  if (!ok_) return;
  if (fade_frames <= 0) ambient_end();
  else g_ambient_total = g_ambient_left = fade_frames;
}

void Backend3ds::ambient_volume(int volume) {
  if (!ok_) return;
  g_ambient_volume = volume;
  if (g_ambient_left == 0) set_mix(kAmbientChannel, volume);
}

void Backend3ds::update() {
  if (!ok_) return;
  if (g_ambient_left > 0) {
    if (--g_ambient_left == 0) ambient_end();
    else set_mix(kAmbientChannel, g_ambient_volume * g_ambient_left / g_ambient_total);
  }
  if (g_fade_left <= 0) return;
  --g_fade_left;
  set_mix(kMusicChannel, g_music_volume * g_fade_left / (g_fade_total > 0 ? g_fade_total : 1));
  if (g_fade_left == 0) post_stop(g_music);
}

}  // namespace pif::audio
#endif  // __3DS__
