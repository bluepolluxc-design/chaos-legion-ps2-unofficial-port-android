// The PC version keeps 15 small effect pictures (TIM/pc/PERM_CL4_ADDTEX00..14) that the PS2 disc does not have:
// each is made of areas of the PS2 effect sheet PERM_CL4 in one particular palette. This rebuilds them.
// Areas and palettes come from the registers the game still writes for the PS2; the ones marked "guess" do not.
#include <sys/stat.h>
#include <cstring>
#include <memory>
#include <stdexcept>
#include "convert.h"
namespace ps2 {
namespace {
struct Part { int8_t sheet; int16_t dx, dy, dw, dh, sx, sy, sw, sh; int8_t bank; };
struct Size { int16_t w, h; };
constexpr Size kSizes[15] = {{128, 32}, {512, 128}, {256, 128}, {256, 64}, {128, 64}, {64, 32}, {160, 32}, {64, 32},
                             {128, 64}, {128, 32}, {128, 32}, {64, 32}, {64, 64}, {64, 64}, {64, 32}};
#define GLOW(s, x, y, b) {s, x, y, 32, 32, 416, 128, 32, 32, b}
#define BALL(x, y, b) {2, x, y, 64, 64, 0, 128, 64, 64, b}
#define SMOKE(y, b) {1, 0, y, 512, 32, 512, 0, 512, 32, b}
#define RING(x, y, b) {3, x, y, 64, 32, 544, 32, 64, 32, b}
#define NOISE(s, b) {s, 0, 0, 64, 32, 608, 32, 64, 32, b}
#define BOLT(x, y, b) {4, x, y, 64, 16, 480, 32, 64, 16, b}
#define TRAIL(y, b) {8, 0, y, 128, 16, 576, 64, 128, 16, b}
constexpr Part kParts[] = {
  GLOW(0, 0, 0, 13), GLOW(0, 32, 0, 15), GLOW(0, 64, 0, 38), GLOW(0, 96, 0, 39),
  SMOKE(0, 11), SMOKE(32, 15), SMOKE(64, 12), SMOKE(96, 8 /* guess */),
  BALL(0, 0, 10), BALL(64, 0, 25), BALL(128, 0, 45), BALL(192, 0, 13 /* guess */),
  BALL(0, 64, 6), BALL(64, 64, 13 /* guess */), BALL(128, 64, 10 /* guess */), BALL(192, 64, 10 /* guess */),
  RING(0, 0, 6), RING(64, 0, 25), RING(128, 0, 8), RING(192, 0, 45),
  RING(0, 32, 6), RING(64, 32, 25), RING(128, 32, 8), RING(192, 32, 45),
  BOLT(0, 0, 30), BOLT(64, 0, 30), BOLT(0, 16, 30), BOLT(64, 16, 25), BOLT(0, 32, 30), BOLT(64, 32, 30), BOLT(0, 48, 8), BOLT(64, 48, 25),
  NOISE(5, 25), {6, 0, 0, 160, 32, 256, 128, 160, 32, 9}, NOISE(7, 6 /* guess */),
  TRAIL(0, 45), TRAIL(16, 46), TRAIL(32, 12), TRAIL(48, 12),
  {9, 0, 0, 128, 32, 32, 32, 128, 32, 10 /* area is a guess */}, {10, 0, 0, 128, 32, 32, 32, 128, 32, 8 /* area is a guess */},
  NOISE(11, 8), {12, 0, 0, 64, 64, 352, 0, 48, 64, 25}, {13, 0, 0, 64, 64, 352, 0, 48, 64, 24}, {14, 0, 0, 64, 24, 960, 32, 64, 24, 44},
};
#undef GLOW
#undef BALL
#undef SMOKE
#undef RING
#undef NOISE
#undef BOLT
#undef TRAIL
constexpr int kW = 1024, kH = 256, kBanks = 47;
}  // namespace

std::vector<Bytes> effect_pictures(const Bytes& in) {
  if (in.size() < 0x40 || memcmp(in.data(), "TIM2", 4) != 0) throw std::runtime_error("PERM_CL4 is not a TIM2 texture");
  const size_t at = in[5] ? 0x80 : 0x10; if (at + 0x30 > in.size()) throw std::runtime_error("PERM_CL4 is cut short");
  uint32_t img_len; uint16_t head, w, h;
  memcpy(&img_len, &in[at + 8], 4); memcpy(&head, &in[at + 12], 2); memcpy(&w, &in[at + 20], 2); memcpy(&h, &in[at + 22], 2);
  const size_t img = at + head, pal = img + size_t(img_len);
  if (w != kW || h != kH || in[at + 19] != 4 || (in[at + 18] & 0x3f) != 3 || img_len < kW * kH / 2 || pal + kBanks * 64 > in.size()) throw std::runtime_error("PERM_CL4 is not the expected sheet");
  std::vector<Bytes> out;
  for (const Size& s : kSizes) {  // 32-bit TGA, first row on top
    Bytes o(18 + size_t(s.w) * s.h * 4, 0);
    o[2] = 2; o[12] = s.w & 255; o[13] = s.w >> 8; o[14] = s.h & 255; o[15] = s.h >> 8; o[16] = 32; o[17] = 0x28;
    out.push_back(std::move(o));
  }
  for (const Part& p : kParts) for (int y = 0; y < p.dh; ++y) for (int x = 0; x < p.dw; ++x) {
    const int sx = p.sx + x * p.sw / p.dw, sy = p.sy + y * p.sh / p.dh, i = sy * kW + sx;
    const uint8_t* c = &in[pal + size_t(p.bank * 16 + (in[img + i / 2] >> (4 * (i & 1)) & 15)) * 4];
    uint8_t* d = &out[p.sheet][18 + size_t((p.dy + y) * kSizes[p.sheet].w + p.dx + x) * 4];
    d[0] = c[2]; d[1] = c[1]; d[2] = c[0]; d[3] = static_cast<uint8_t>(c[3] >= 128 ? 255 : c[3] * 2);
  }
  return out;
}

// The PS2 draws the same effect sheet in different colours by switching its palette. A picture file has one palette per
// area, so the sheet is kept once more in each palette that is not the usual one of its area (kEffectBanks).
Bytes effect_sheet(const Bytes& in, int bank) {
  if (in.size() < 0x40 || memcmp(in.data(), "TIM2", 4) != 0) throw std::runtime_error("PERM_CL4 is not a TIM2 texture");
  const size_t at = in[5] ? 0x80 : 0x10; if (at + 0x30 > in.size()) throw std::runtime_error("PERM_CL4 is cut short");
  uint32_t img_len; uint16_t head, w, h;
  memcpy(&img_len, &in[at + 8], 4); memcpy(&head, &in[at + 12], 2); memcpy(&w, &in[at + 20], 2); memcpy(&h, &in[at + 22], 2);
  const size_t img = at + head, pal = img + size_t(img_len) + size_t(bank) * 64;
  if (w != kW || h != kH || in[at + 19] != 4 || (in[at + 18] & 0x3f) != 3 || img_len < kW * kH / 2 || bank < 0 || bank >= kBanks || pal + 64 > in.size()) throw std::runtime_error("PERM_CL4 is not the expected sheet");
  const bool opaque = bank == 10 || bank == 39;  // drawn with TCC = 0: the PS2 ignores the palette's transparency
  Bytes o(18 + size_t(kW) * kH * 4, 0);
  o[2] = 2; o[12] = kW & 255; o[13] = kW >> 8; o[14] = kH & 255; o[15] = kH >> 8; o[16] = 32; o[17] = 0x28;
  for (int i = 0; i < kW * kH; ++i) {
    const uint8_t* c = &in[pal + size_t(in[img + i / 2] >> (4 * (i & 1)) & 15) * 4];
    uint8_t* d = &o[18 + size_t(i) * 4];
    d[0] = c[2]; d[1] = c[1]; d[2] = c[0]; d[3] = static_cast<uint8_t>(c[3] >= 128 || opaque ? 255 : c[3] * 2);
  }
  return o;
}

int add_effect_pictures(const std::string& data_dir) {
  constexpr int kRecipe = 2;  // raise when the pictures made here change, so that those made earlier are replaced
  constexpr int kEffectBanks[] = {9, 10, 25, 34, 39, 46};  // as in CL_Gs_ClutBankToSubIdx
  const std::string dir = data_dir + "/TIM/pc", stamp = dir + "/made_from_ps2.txt";
  auto open = [](const std::string& p, const char* m) { return std::unique_ptr<FILE, int (*)(FILE*)>(fopen(p.c_str(), m), fclose); };
  auto name = [&](int i) { char s[40]; snprintf(s, sizeof s, "/PERM_CL4_ADDTEX%02d.tga", i); return dir + s; };
  int made = 0; if (auto f = open(stamp, "r")) { if (fscanf(f.get(), "%d", &made) != 1) made = 0; }
  if (made == kRecipe || (made == 0 && open(name(0), "rb"))) return 0;  // done, or the PC version's own files
  auto f = open(data_dir + "/TIM/PERM_CL4.tga", "rb"); if (!f) return 0;
  Bytes in(1 << 20); in.resize(fread(in.data(), 1, in.size(), f.get()));
  const std::vector<Bytes> pics = effect_pictures(in);
  mkdir(dir.c_str(), 0770);
  if (auto s = open(stamp, "w")) fputs("-1\n", s.get());  // a run that is cut short starts over
  for (size_t i = 0; i < pics.size(); ++i) {
    auto o = open(name(int(i)), "wb");
    if (!o || fwrite(pics[i].data(), 1, pics[i].size(), o.get()) != pics[i].size() || fflush(o.get()) != 0) throw std::runtime_error("could not write " + name(int(i)));
  }
  for (int bank : kEffectBanks) {
    const Bytes o = effect_sheet(in, bank);
    char s[40]; snprintf(s, sizeof s, "/PERM_CL4_BANK%02d.tga", bank);
    auto to = open(dir + s, "wb");
    if (!to || fwrite(o.data(), 1, o.size(), to.get()) != o.size() || fflush(to.get()) != 0) throw std::runtime_error(std::string("could not write ") + s);
  }
  if (auto s = open(stamp, "w")) fprintf(s.get(), "%d\n", kRecipe);
  return int(pics.size());
}
}  // namespace ps2
