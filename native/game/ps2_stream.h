// Plays the music files the converter makes from the PS2 disc (ps2/adpcm.h), resampled to the mixer's 44.1 kHz.
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>
#include "../ps2/adpcm.h"
class Ps2Stream {
 public:
  ~Ps2Stream() { if (f_) fclose(f_); }
  Ps2Stream() = default;
  Ps2Stream(const Ps2Stream&) = delete;
  Ps2Stream& operator=(const Ps2Stream&) = delete;
  static bool is_ours(const uint8_t* head) { return memcmp(head, "PS2A", 4) == 0; }
  // Takes over the file when it succeeds.
  bool open(FILE* f) {
    uint32_t h[4]; if (fseek(f, 0, SEEK_SET) != 0 || fread(h, 1, 16, f) != 16 || memcmp(h, "PS2A", 4) != 0) return false;
    if (h[1] < 4000 || h[1] > 96000 || h[2] == 0 || h[2] > (1u << 24) || (h[3] != 0xffffffffu && h[3] >= h[2])) return false;
    frames_ = h[2]; loop_ = h[3]; step_ = (uint64_t(h[1]) << 32) / 44100; f_ = f; buf_.resize(kChunk * 32);
    if (!seek(0)) { f_ = nullptr; return false; }
    next(); next(); return true;
  }
  bool loops() const { return loop_ != 0xffffffffu; }
  bool ended() const { return ended_; }
  // Fills stereo samples; returns how many before the end of the music.
  int read(int16_t* out, int n) {
    int i = 0;
    for (; i < n && !ended_; ++i) {
      const int64_t t = int64_t(at_ >> 16);
      for (int c = 0; c < 2; ++c) out[i * 2 + c] = int16_t(prev_[c] + ((int64_t(cur_[c] - prev_[c]) * t) >> 16));
      at_ += step_; while (at_ >> 32) { at_ -= uint64_t(1) << 32; next(); }
    }
    return i;
  }
 private:
  static constexpr uint32_t kChunk = 512;
  bool seek(uint32_t frame) {
    if (fseek(f_, long(ps2::kTrackHeader + uint64_t(frame) * 32), SEEK_SET) != 0) return false;
    frame_ = frame; have_ = used_ = 0; return true;
  }
  void next() {
    if (pos_ == 28 && !decode()) { ended_ = true; return; }
    for (int c = 0; c < 2; ++c) { prev_[c] = cur_[c]; cur_[c] = pcm_[pos_ * 2 + c]; }
    ++pos_;
  }
  bool decode() {
    if (used_ == have_) {
      if (frame_ == frames_ && (!loops() || !seek(loop_))) return false;
      const uint32_t want = frames_ - frame_ < kChunk ? frames_ - frame_ : kChunk;
      have_ = uint32_t(fread(buf_.data(), 32, want, f_)); used_ = 0; if (have_ == 0) return false; frame_ += have_;
    }
    for (int c = 0; c < 2; ++c) ch_[c].frame(&buf_[used_ * 32 + size_t(c) * 16], pcm_ + c, 2);
    ++used_; pos_ = 0; return true;
  }
  FILE* f_ = nullptr; std::vector<uint8_t> buf_; ps2::Adpcm ch_[2];
  uint32_t frames_ = 0, loop_ = 0, frame_ = 0, have_ = 0, used_ = 0;
  uint64_t step_ = 0, at_ = 0; int pos_ = 28; int16_t pcm_[56], prev_[2] = {}, cur_[2] = {}; bool ended_ = false;
};
