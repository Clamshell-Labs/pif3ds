#pragma once
#include "audio/director.h"

// ndsp playback (D-058): the music and the ME stream from audio.pak on a
// worker thread (Ogg Vorbis through Tremor, four 4096-frame buffers each);
// SEs are decoded whole on first use and cached; the BGS too, and loops on
// its own channel. Needs the DSP firmware
// (sdmc:/3ds/dspfirm.cdc, dumped with DSP1); without it init() fails and the
// game runs silent.
namespace pif::audio {

class Backend3ds final : public Backend {
 public:
  ~Backend3ds() override { shutdown(); }
  bool init(const char* pack_path);
  void shutdown();
  bool ok() const { return ok_; }

  void music_play(const Sound& s, int volume, int pitch) override;
  void music_stop(int fade_frames) override;
  void music_pause(bool paused) override;
  void music_volume(int volume) override;
  void jingle_play(const Sound& s, int volume, int pitch) override;
  void jingle_stop() override;
  bool jingle_playing() const override;
  void se_play(const Sound& s, int volume, int pitch) override;
  void se_stop() override;
  void ambient_play(const Sound& s, int volume, int pitch) override;
  void ambient_stop(int fade_frames) override;
  void ambient_volume(int volume) override;
  void update() override;

 private:
  bool ok_ = false;
};

}  // namespace pif::audio
