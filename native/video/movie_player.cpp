#include "movie_player.h"
#include <psp2/kernel/clib.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include "mpeg2.h"
#include "ps2/adpcm.h"
namespace {
using Bytes = std::vector<uint8_t>;
uint32_t le32(const uint8_t* p) { return uint32_t(p[0] | p[1] << 8 | p[2] << 16) | uint32_t(p[3]) << 24; }

// Takes the stream apart: whole coded pictures and 16-bit stereo sound.
struct Splitter {
  uint8_t track = 0;  // where there are two, 0 is Japanese and 1 English
  FILE* f = nullptr; Bytes in; size_t at = 0; bool end = false;
  Bytes es; size_t scan = 0; bool slice = false; std::deque<Bytes> pictures;
  Bytes snd; bool head = false; uint32_t type = 0, rate = 48000, channels = 2, block = 0; ps2::Adpcm ch[2];
  std::vector<int16_t> pcm; int width = 0, height = 0; double fps = 30000.0 / 1001; uint64_t odd = 0;
  ~Splitter() { if (f) fclose(f); }
  bool open(const char* path) {
    f = fopen(path, "rb"); if (!f) return false;
    Bytes b(2u << 20); b.resize(fread(b.data(), 1, b.size(), f)); rewind(f);
    for (size_t i = 0; i + 32 < b.size(); ++i) if (b[i] == 0 && b[i + 1] == 0 && b[i + 2] == 1 && b[i + 3] == 0xbd) {
      const size_t h = i + 9 + b[i + 8]; if (h + 4 <= b.size() && b[h] == 0xff && b[h + 1] == 0xa0 && b[h + 3] == 1) { track = 1; break; }
    }
    return true;
  }
  bool need(size_t n) {
    if (in.size() - at >= n) return true;
    if (at) { in.erase(in.begin(), in.begin() + long(at)); at = 0; }
    const size_t have = in.size(), want = std::max<size_t>(n, 1u << 18); in.resize(want);
    const size_t got = fread(in.data() + have, 1, want - have, f); in.resize(have + got); return in.size() >= n;
  }
  void video(const uint8_t* p, size_t n) {
    es.insert(es.end(), p, p + n);
    for (; scan + 4 <= es.size(); ++scan) {
      if (es[scan] || es[scan + 1] || es[scan + 2] != 1) continue;
      const uint8_t c = es[scan + 3];
      if (c == 0xb3 && scan + 8 <= es.size() && !width) {
        width = es[scan + 4] << 4 | es[scan + 5] >> 4; height = (es[scan + 5] & 15) << 8 | es[scan + 6];
        static const double k[16] = {0, 24000. / 1001, 24, 25, 30000. / 1001, 30, 50, 60000. / 1001, 60}; if (k[es[scan + 7] & 15] > 0) fps = k[es[scan + 7] & 15];
      }
      if (c >= 1 && c <= 0xaf) slice = true;
      else if (slice && (c == 0 || c == 0xb3 || c == 0xb8 || c == 0xb7)) cut();
    }
  }
  void cut() { pictures.emplace_back(es.begin(), es.begin() + long(scan)); pictures.back().resize(scan + 16); es.erase(es.begin(), es.begin() + long(scan)); scan = 0; slice = false; }
  void sound(const uint8_t* p, size_t n) {
    snd.insert(snd.end(), p, p + n); size_t u = 0;
    if (!head) {
      if (snd.size() < 40) return;
      if (memcmp(snd.data(), "SShd", 4) != 0 || memcmp(snd.data() + 32, "SSbd", 4) != 0) { ++odd; snd.clear(); return; }
      type = le32(&snd[8]); rate = le32(&snd[12]); channels = le32(&snd[16]); block = le32(&snd[20]); u = 40; head = true;
      if (rate < 8000 || rate > 96000 || channels < 1 || channels > 2 || block < 2 || block > 65536 || (block & 1)) { sceClibPrintf("movie: sound not understood"); block = 0; }
    }
    const size_t row = size_t(block) * channels;
    while (row && snd.size() - u >= row) {
      const uint8_t* q = &snd[u]; u += row;
      if (type == 0x10 || type == 2) {  // compressed
        for (size_t o = 0; o + 16 <= block; o += 16) {
          int16_t s[2][28]; for (uint32_t c = 0; c < channels; ++c) ch[c].frame(q + c * block + o, s[c]);
          for (int i = 0; i < 28; ++i) { pcm.push_back(s[0][i]); pcm.push_back(s[channels - 1][i]); }
        }
      } else for (size_t o = 0; o + 2 <= block; o += 2) for (uint32_t c = 0; c < 2; ++c) {
        const uint8_t* s = q + (channels == 2 ? c * block : 0) + o; pcm.push_back(int16_t(type == 0 ? s[0] << 8 | s[1] : s[1] << 8 | s[0]));
      }
    }
    snd.erase(snd.begin(), snd.begin() + long(u));
  }
  bool step() {  // one packet
    if (end) return false;
    if (!need(4)) { finish(); return false; }
    const uint8_t* p = &in[at];
    if (p[0] || p[1] || p[2] != 1) { ++at; ++odd; return true; }
    const uint8_t id = p[3];
    if (id == 0xba) { if (!need(14)) { finish(); return false; } at += (in[at + 4] >> 6) == 1 ? 14 + (in[at + 13] & 7) : 12; if (at > in.size()) at = in.size(); return true; }
    if (id == 0xb9) { finish(); return false; }
    if (id < 0xbb) { at += 4; ++odd; return true; }
    if (!need(6)) { finish(); return false; }
    const size_t len = size_t(in[at + 4] << 8 | in[at + 5]); if (!need(6 + len)) { finish(); return false; }
    p = &in[at + 6]; at += 6 + len;
    if (((id & 0xf0) == 0xe0 || id == 0xbd) && len >= 3 && (p[0] & 0xc0) == 0x80) {
      const size_t h = 3u + p[2]; if (h > len) return true;
      if (id != 0xbd) video(p + h, len - h);
      else if (len - h > 4 && p[h] == 0xff) { if (p[h + 1] == 0xa0 && p[h + 3] == track) sound(p + h + 4, len - h - 4); }  // two tracks: the two voice languages
      else ++odd;
    }
    return true;
  }
  void finish() { end = true; scan = es.size(); if (slice) cut(); }
};

struct Player {
  std::string path; bool loop = false, silent = false; std::thread t; std::mutex m; std::condition_variable cv;
  bool stop = false, done = false, started = false, dry = false; std::deque<Bytes> ready, spare; Bytes shown; std::vector<int16_t> pcm; size_t pcm_at = 0;
  uint32_t rate = 48000; bool sound = false; int width = 0, height = 0; double fps = 30; uint64_t next = 0, eaten = 0; double pos = 0;
  std::chrono::steady_clock::time_point t0, heard;
  double now_locked() const {  // seconds since the start: follows the sound, so that lips fit
    if (!started) return 0;
    const auto n = std::chrono::steady_clock::now();
    if (sound) { const double since = std::min(0.1, std::chrono::duration<double>(n - heard).count()); return std::max(0.0, double(eaten) / rate + since - 0.09); }
    return std::chrono::duration<double>(n - t0).count();
  }
  void run() {
    for (bool first = true;; first = false) {
      Splitter s; Mpeg2 d; bool opened = false; uint64_t pictures = 0; bool flushed = false;
      if (!s.open(path.c_str())) { sceClibPrintf("movie: cannot open %s", path.c_str()); break; }
      Bytes pic;
      for (;;) {
        size_t pics, samples; bool start;
        { std::unique_lock<std::mutex> l(m); if (stop) return; pics = ready.size(); samples = (pcm.size() - pcm_at) / 2; start = started; }
        // No more sound is coming for the pictures at hand: the clock then runs on without it. (SCENE10's sound ends a few
        // seconds before its pictures; the clock stopped with it and the game waited for the end forever.)
        const bool dry_now = s.end || s.pictures.size() >= 400;
        const bool hungry = !s.end && (s.pictures.empty() || (!silent && samples < rate / 2 && s.head));
        if (hungry && s.pictures.size() < 400) {
          for (int i = 0; i < 16 && s.step(); ++i) {}
          if (!s.pcm.empty()) { std::lock_guard<std::mutex> l(m); if (!silent) { rate = s.rate; sound = true; if (pcm_at > 96000) { pcm.erase(pcm.begin(), pcm.begin() + long(pcm_at)); pcm_at = 0; } pcm.insert(pcm.end(), s.pcm.begin(), s.pcm.end()); } s.pcm.clear(); }
        }
        { std::lock_guard<std::mutex> l(m); dry = dry_now; }
        if (pics < 8 && !s.pictures.empty()) {
          if (!opened) {
            opened = true; sceClibPrintf("movie: %s %dx%d %.2f pictures/s, sound %s type=%u %u Hz %u channels", path.c_str(), s.width, s.height, s.fps, s.head ? "yes" : "not yet", s.type, s.rate, s.channels);
            if (!d.open(s.width, s.height)) { sceClibPrintf("movie: the video could not be started"); goto out; }
            std::lock_guard<std::mutex> l(m); width = s.width; height = s.height; fps = s.fps;
          }
          Bytes c = std::move(s.pictures.front()); s.pictures.pop_front();
          { std::lock_guard<std::mutex> l(m); if (!spare.empty()) { pic = std::move(spare.back()); spare.pop_back(); } }
          if (d.decode(c.data(), c.size() - 16, pic)) { ++pictures; std::lock_guard<std::mutex> l(m); ready.push_back(std::move(pic)); pic = Bytes(); }
          continue;
        }
        if (s.end && s.pictures.empty()) {
          if (opened && pics < 8 && !flushed) { if (d.flush(pic)) { ++pictures; std::lock_guard<std::mutex> l(m); ready.push_back(std::move(pic)); pic = Bytes(); } else flushed = true; continue; }
          if (flushed || !opened) break;
        }
        if (!start && pics >= 8) { std::lock_guard<std::mutex> l(m); started = true; t0 = heard = std::chrono::steady_clock::now(); }
        if (hungry && s.pictures.size() < 400) continue;
        std::unique_lock<std::mutex> l(m); cv.wait_for(l, std::chrono::milliseconds(4), [&] { return stop; });
      }
      sceClibPrintf("movie: read to the end, %llu pictures, %d errors, %llu odd bytes", static_cast<unsigned long long>(pictures), d.errors, static_cast<unsigned long long>(s.odd));
      if (!loop || pictures == 0) break;
      (void)first;
    }
  out:
    std::lock_guard<std::mutex> l(m); done = true; if (!started) { started = true; t0 = heard = std::chrono::steady_clock::now(); }
  }
};
std::mutex g_m; std::shared_ptr<Player> g;
std::shared_ptr<Player> get() { std::lock_guard<std::mutex> l(g_m); return g; }
}  // namespace

bool movie_open(const char* path, bool loop, bool silent) {
  movie_close(); if (FILE* f = fopen(path, "rb")) fclose(f); else return false;
  auto p = std::make_shared<Player>(); p->path = path; p->loop = loop; p->silent = silent; p->t = std::thread([q = p.get()] { q->run(); });
  std::lock_guard<std::mutex> l(g_m); g = p; return true;
}
void movie_close() {
  std::shared_ptr<Player> p; { std::lock_guard<std::mutex> l(g_m); p.swap(g); }
  if (!p) return;
  { std::lock_guard<std::mutex> l(p->m); p->stop = true; } p->cv.notify_all(); p->t.join();
}
bool movie_active() {
  auto p = get(); if (!p) return false; std::lock_guard<std::mutex> l(p->m);
  return !p->done || !p->ready.empty() || (p->sound && p->pcm_at + 2 < p->pcm.size() && p->now_locked() < double(p->next) / p->fps + 3);
}
const uint8_t* movie_picture(int* w, int* h) {
  auto p = get(); if (!p) return nullptr; std::lock_guard<std::mutex> l(p->m); if (!p->started) return nullptr;
  const double t = p->now_locked(); bool got = false;
  while (!p->ready.empty() && double(p->next) / p->fps <= t) {
    if (!p->shown.empty()) p->spare.push_back(std::move(p->shown));
    p->shown = std::move(p->ready.front()); p->ready.pop_front(); ++p->next; got = true;
  }
  *w = p->width; *h = p->height; return got ? p->shown.data() : nullptr;
}
uint64_t movie_time_ms() { auto p = get(); if (!p) return 0; std::lock_guard<std::mutex> l(p->m); return uint64_t(p->now_locked() * 1000); }
void movie_mix(int16_t* out, int frames, int rate) {
  auto p = get(); if (!p) return; std::lock_guard<std::mutex> l(p->m); if (!p->started || !p->sound) return;
  const double step = double(p->rate) / rate; const int16_t* s = p->pcm.data(); const size_t n = p->pcm.size() / 2; size_t at = p->pcm_at / 2; int i = 0;
  for (; i < frames && at + 1 < n; ++i) {
    for (int c = 0; c < 2; ++c) { const int v = out[i * 2 + c] + int(s[at * 2 + c] + (s[at * 2 + 2 + c] - s[at * 2 + c]) * p->pos); out[i * 2 + c] = int16_t(std::clamp(v, -32768, 32767)); }
    p->pos += step; while (p->pos >= 1) { p->pos -= 1; ++at; ++p->eaten; }
  }
  if (i < frames && (p->done || p->dry)) p->eaten += uint64_t((frames - i) * step);  // sound ran out first: let the pictures finish
  p->pcm_at = at * 2; p->heard = std::chrono::steady_clock::now();
}
