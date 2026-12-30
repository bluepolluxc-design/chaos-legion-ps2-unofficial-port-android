// Turns the PS2 disc's sound into files the PC code loads under its own names.
// Effects: Sony sample bank (header + PS2 ADPCM) and Capcom's request table become a .gsd bank.
// Music: the interleaved PS2 ADPCM tracks are copied as they are into a small container (game/ps2_stream.h).
#include "convert.h"
#include "adpcm.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <stdexcept>
#include <tuple>
namespace ps2 {
namespace {
struct Place { uint32_t sector, size; };
struct Bank { const char* path; Place part[3]; };  // header, samples, requests
struct Track { const char* path; const char* battle; Place at; int channels, rate, loop; };
#include "sound_slus20695.inc"
constexpr int kRate = 44100;             // the game's mixer does not resample
constexpr double kTick = 1.0 / 240;      // the sound driver's clock
constexpr uint32_t kInterleave = 0x3800;

[[noreturn]] void bad(const char* m) { throw std::runtime_error(m); }
uint32_t r32(const Bytes& b, size_t o) { if (o + 4 > b.size()) bad("sound data is cut short"); uint32_t v; memcpy(&v, &b[o], 4); return v; }
uint16_t r16(const Bytes& b, size_t o) { if (o + 2 > b.size()) bad("sound data is cut short"); uint16_t v; memcpy(&v, &b[o], 2); return v; }
uint8_t r8(const Bytes& b, size_t o) { if (o >= b.size()) bad("sound data is cut short"); return b[o]; }
void w32(Bytes& b, size_t o, uint32_t v) { memcpy(&b[o], &v, 4); }

using Pcm = std::vector<float>;
struct Sample { Pcm pcm; int rate = 0; long loop = -1; };  // loop: first repeated sample, -1 = plays once
struct Voice { int vag, semitones; float vol; };

struct Reader {
  const Bytes &hd, &bd; size_t prog = 0, sets = 0, samples = 0, vags = 0;
  std::map<int, Sample> cache;
  Reader(const Bytes& h, const Bytes& b) : hd(h), bd(b) {
    if (hd.size() < 0x30 || memcmp(&hd[0x10], "IECSdaeH", 8)) bad("this is not a sound bank");
    if (r32(hd, 0x20) != bd.size()) bad("the sound bank's samples have another size than expected");
    prog = r32(hd, 0x24); sets = r32(hd, 0x28); samples = r32(hd, 0x2c); vags = r32(hd, 0x30);
  }
  size_t item(size_t chunk, uint32_t i) const {
    if (i > r32(hd, chunk + 12)) bad("sound bank entry out of range");
    const uint32_t o = r32(hd, chunk + 16 + 4 * size_t(i)); if (o == 0xffffffffu) bad("empty sound bank entry"); return chunk + o;
  }
  std::vector<Voice> voices(int note) const {  // everything that sounds for one key of program 0
    std::vector<Voice> out; const size_t p = item(prog, 0); const uint32_t at = r32(hd, p), n = r8(hd, p + 4), size = r8(hd, p + 5);
    for (uint32_t i = 0; i < n; ++i) {
      const size_t s = p + at + size_t(i) * size;
      if (note < (r8(hd, s + 2) & 127) || note > (r8(hd, s + 4) & 127)) continue;
      const size_t set = item(sets, r16(hd, s));
      for (int j = 0, m = r8(hd, set + 3); j < m; ++j) {
        const size_t q = item(samples, r16(hd, set + 4 + 2 * size_t(j)));
        out.push_back({r16(hd, q), note - (r8(hd, q + 11) & 127) + int8_t(r8(hd, s + 0x12)), r8(hd, s + 0x10) / 128.f});
      }
    }
    return out;
  }
  const Sample& sample(int vag) {
    auto it = cache.find(vag); if (it != cache.end()) return it->second;
    Sample s; const size_t v = item(vags, uint32_t(vag)); size_t o = r32(hd, v); s.rate = r16(hd, v + 4);
    if (s.rate < 1000 || s.rate > 96000) bad("odd sample rate");
    Adpcm d; int16_t out[28];
    for (bool first = true;; first = false, o += 16) {
      if (o + 16 > bd.size()) break;
      const uint8_t flags = bd[o + 1]; if (flags == 7) break;
      if (first && std::all_of(&bd[o], &bd[o] + 16, [](uint8_t c) { return c == 0; })) continue;  // the bank's empty lead-in
      if (flags & 4) s.loop = long(s.pcm.size());
      d.frame(&bd[o], out); for (int16_t x : out) s.pcm.push_back(x / 32768.f);
      if (flags & 1) { if (!(flags & 2)) s.loop = -1; break; }
    }
    if (s.loop >= long(s.pcm.size())) s.loop = -1;
    return cache.emplace(vag, std::move(s)).first->second;
  }
};

struct Note { double at, length; std::vector<Voice> voices; };  // length < 0: until it ends
// Adds one voice to a mono mix at 44.1 kHz.
void mix(Reader& rd, const Note& n, const Voice& v, Pcm& out) {
  const Sample& s = rd.sample(v.vag); const long len = long(s.pcm.size()); if (len < 4) return;
  const double step = s.rate * std::pow(2.0, v.semitones / 12.0) / kRate;
  double hold = n.length;
  if (s.loop >= 0 && hold < 0) hold = std::max(2.0, len / (step * kRate));   // nothing stops it, so end it gently
  const double fade = n.length < 0 ? .4 : .01, end = hold < 0 ? 1e9 : hold;
  const size_t from = size_t(n.at * kRate);
  auto at = [&](long i) -> float { if (i < 0) return 0; if (i >= len) { if (s.loop < 0) return 0; i = s.loop + (i - s.loop) % (len - s.loop); } return s.pcm[size_t(i)]; };
  for (size_t i = 0;; ++i) {
    const double t = double(i) / kRate, p = double(i) * step;
    if (t >= end + fade || (s.loop < 0 && p >= len) || t > 30) break;
    const long k = long(p); const float f = float(p - k), a = at(k - 1), b = at(k), c = at(k + 1), d = at(k + 2);
    float x = b + .5f * f * (c - a + f * (2 * a - 5 * b + 4 * c - d + f * (3 * (b - c) + d - a)));
    if (t > end) x *= float(1 - (t - end) / fade);
    if (out.size() <= from + i) out.resize(from + i + 1);
    out[from + i] += x * v.vol;
  }
}

struct Layer { uint32_t wave, vol, choice; };  // choice 0 = always, 1.. = one of these is picked each time
constexpr uint32_t kSilence = 0xffffffffu;
struct Maker {
  Reader rd; const Bytes& tq; std::vector<Pcm> waves; std::map<std::tuple<int, int, int>, uint32_t> known; SoundStats& st;
  uint32_t add(Pcm p) { waves.push_back(std::move(p)); return uint32_t(waves.size() - 1); }
  // One wave per different sample, pitch and volume.
  void single(int note, uint32_t choice, std::vector<Layer>& out) {
    for (const Voice& v : rd.voices(note)) {
      const auto key = std::make_tuple(v.vag, v.semitones, int(v.vol * 128)); auto it = known.find(key);
      if (it == known.end()) { Pcm p; mix(rd, Note{0, -1, {}}, v, p); if (rd.sample(v.vag).loop >= 0) ++st.cut_loops; it = known.emplace(key, add(std::move(p))).first; }
      out.push_back({it->second, 127, choice});
    }
  }
  std::vector<Layer> request(uint32_t i) {
    size_t o = r32(tq, 0x10 + 4 * size_t(i)) & 0x1ffff; double now = 0; std::vector<Layer> out; std::vector<Note> notes; std::map<int, size_t> open;
    bool waited = false; std::vector<int> choices; std::vector<int> plain;
    auto play = [&](int note, int vel) {
      if (vel == 0) { auto f = open.find(note); if (f != open.end()) { Note& n = notes[f->second]; n.length = now - n.at; open.erase(f); } return; }
      plain.push_back(note); open[note] = notes.size(); notes.push_back({now, -1, rd.voices(note)});
      for (Voice& v : notes.back().voices) v.vol *= vel / 127.f;
    };
    for (int guard = 0; guard < 2000; ++guard) {
      const uint8_t c = r8(tq, o++);
      if (c < 0x80) { const uint8_t b = r8(tq, o); if (b & 0x80) now += (c * 4 + 3) * kTick; else { now += (c + (b << 7)) * kTick; ++o; } waited = true; }
      else if (c < 0xe0) { uint8_t b = r8(tq, o++); if (b & 0x80) b = r8(tq, o++); play((c & 0x7f) + 12, b); }
      else if (c == 0xea) {
        const int n = r8(tq, o); o += 2; if (n == 0) bad("empty random sound");
        for (int k = 0; k < n; ++k, o += 2) choices.push_back(r8(tq, o) && r8(tq, o + 1) ? (r8(tq, o) & 0x7f) + 12 : -1);
      }
      else if (c == 0xfe) { if (r8(tq, o++)) break; }
      else if (c == 0xff) break;
      else if (c == 0xe2 || c == 0xfd) ++o;          // instrument (always 0), priority
      else if (c == 0xf9) { o += 4; ++st.echo; }     // changes the echo; the port has none
      else bad("unknown sound request");
    }
    if (!choices.empty()) {
      if (!plain.empty() || waited) bad("unexpected random sound");
      for (size_t k = 0; k < choices.size(); ++k) { if (choices[k] < 0) out.push_back({kSilence, 0, uint32_t(k + 1)}); else single(choices[k], uint32_t(k + 1), out); }
      ++st.random;
    } else if (!waited) for (int n : plain) single(n, 0, out);
    else if (!notes.empty()) { Pcm p; for (const Note& n : notes) for (const Voice& v : n.voices) mix(rd, n, v, p); out.push_back({add(std::move(p)), 127, 0}); ++st.sequences; }
    if (!out.empty()) ++st.requests;
    return out;
  }
};
void pad16(Bytes& b) { b.resize((b.size() + 15) & ~size_t(15)); }
}  // namespace

Bytes convert_bank(const Bytes& hd, const Bytes& bd, const Bytes& tq, SoundStats* stats) {
  SoundStats none; SoundStats& st = stats ? *stats : none;
  if (tq.size() < 0x10 || memcmp(&tq[0], "DSPCqesC", 8)) bad("this is not a sound request table");
  Maker m{Reader(hd, bd), tq, {}, {}, st}; const uint32_t n = r16(tq, 0xe);
  std::vector<std::vector<Layer>> cues(n); for (uint32_t i = 0; i < n; ++i) cues[i] = m.request(i);
  Bytes out(0x30 + 16 * (size_t(n) + m.waves.size())); memcpy(&out[0], "GSD\0", 4); memcpy(&out[8], "PS2\0", 4);
  w32(out, 0x14, n); w32(out, 0x1c, uint32_t(m.waves.size()));
  for (uint32_t i = 0; i < n; ++i) {
    pad16(out); w32(out, 0x30 + 16 * size_t(i) + 8, uint32_t(cues[i].size()));
    for (const Layer& l : cues[i]) { const size_t o = out.size(); out.resize(o + 0x14); w32(out, o, 2); w32(out, o + 8, l.wave); w32(out, o + 12, l.vol); w32(out, o + 16, l.choice); }
  }
  for (size_t w = 0; w < m.waves.size(); ++w) {
    pad16(out); const Pcm& p = m.waves[w]; const size_t o = out.size(), bytes = p.size() * 2, e = 0x30 + 16 * (n + w);
    float top = 1; for (float x : p) top = std::max(top, std::fabs(x)); if (top > 1) ++st.too_loud;
    out.resize(o + 44 + bytes); memcpy(&out[o], "RIFF", 4); w32(out, o + 4, uint32_t(36 + bytes)); memcpy(&out[o + 8], "WAVEfmt ", 8);
    w32(out, o + 16, 16); w32(out, o + 20, 1 | 1u << 16); w32(out, o + 24, kRate); w32(out, o + 28, kRate * 2); w32(out, o + 32, 2 | 16u << 16); memcpy(&out[o + 36], "data", 4); w32(out, o + 40, uint32_t(bytes));
    for (size_t i = 0; i < p.size(); ++i) { const int16_t x = int16_t(std::lround(p[i] / top * 32767)); memcpy(&out[o + 44 + 2 * i], &x, 2); }
    w32(out, e + 8, uint32_t(44 + bytes)); w32(out, e + 12, uint32_t(w)); ++st.waves;
  }
  return out;
}

Bytes convert_track(const Bytes& in, int channels, int first, int rate, int loop) {
  const size_t group = size_t(kInterleave) * size_t(channels), blocks = in.size() / group, per = kInterleave / 16;
  if (channels < 2 || first + 2 > channels || blocks == 0 || in.size() % group) bad("unexpected music track size");
  auto frame = [&](size_t f, int ch) { return &in[(f / per) * group + size_t(first + ch) * kInterleave + (f % per) * 16]; };
  size_t begin = 0, end = 0, back = 0, all = blocks * per;
  if (loop) {
    back = size_t(loop) / size_t(channels) * per; if (loop % channels || back >= all) bad("odd music loop");
    while (begin < back && !(frame(begin, 0)[1] & 4)) ++begin;       // silent lead-in
    if (begin == back) begin = 0;
    for (end = back; end < all && !(frame(end, 0)[1] & 1); ++end) {}
  } else for (; end < all && !(frame(end, 0)[1] & 1); ++end) {}
  if (end < all) ++end;
  Bytes out(kTrackHeader + (end - begin) * 32); memcpy(&out[0], "PS2A", 4);
  w32(out, 4, uint32_t(rate)); w32(out, 8, uint32_t(end - begin)); w32(out, 12, loop ? uint32_t(back - begin) : 0xffffffffu);
  for (size_t f = begin; f < end; ++f) for (int c = 0; c < 2; ++c) memcpy(&out[kTrackHeader + (f - begin) * 32 + size_t(c) * 16], frame(f, c), 16);
  return out;
}

void convert_sound(const std::function<Bytes(uint32_t sector, uint32_t size)>& read, const std::function<void(const char*, const Bytes&)>& write,
                   const std::function<void(const char*, const std::exception*)>& done, SoundStats* stats) {
  for (const Bank& b : kBanks) {
    try { write(b.path, convert_bank(read(b.part[0].sector, b.part[0].size), read(b.part[1].sector, b.part[1].size), read(b.part[2].sector, b.part[2].size), stats)); done(b.path, nullptr); }
    catch (const std::exception& e) { done(b.path, &e); }
  }
  for (const Track& t : kTracks) {
    try {
      const Bytes in = read(t.at.sector, t.at.size); write(t.path, convert_track(in, t.channels, 0, t.rate, t.loop));
      if (t.battle && t.channels == 4) write(t.battle, convert_track(in, 4, 2, t.rate, t.loop));
      done(t.path, nullptr);
    } catch (const std::exception& e) { done(t.path, &e); }
  }
}
int sound_count() { return int(sizeof kBanks / sizeof kBanks[0] + sizeof kTracks / sizeof kTracks[0]); }
}  // namespace ps2
