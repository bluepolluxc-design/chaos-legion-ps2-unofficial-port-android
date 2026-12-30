#include "tim2.h"
#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <vector>
namespace {
// PS2 alpha runs 0..128.
void texel(const uint8_t* p, int type, uint8_t* out) {
  int r, g, b, a;
  if (type == 3) { r = p[0]; g = p[1]; b = p[2]; a = p[3]; }
  else if (type == 2) { r = p[0]; g = p[1]; b = p[2]; a = 128; }
  else { const int v = p[0] | p[1] << 8; r = (v & 31) * 255 / 31; g = (v >> 5 & 31) * 255 / 31; b = (v >> 10 & 31) * 255 / 31; a = v >> 15 ? 128 : 0; }
  out[0] = static_cast<uint8_t>(r); out[1] = static_cast<uint8_t>(g); out[2] = static_cast<uint8_t>(b);
  out[3] = static_cast<uint8_t>(a >= 128 ? 255 : a * 2);
}
size_t texel_size(int type) { if (type < 1 || type > 3) throw std::runtime_error("unknown texture colour type"); return type + 1u; }
}  // namespace
Image decode_tim2(const uint8_t* d, size_t n) {
  if (n < 0x40 || memcmp(d, "TIM2", 4) != 0) throw std::runtime_error("not a TIM2 texture");
  const size_t at = d[5] ? 0x80 : 0x10; if (at + 0x30 > n) throw std::runtime_error("texture is cut short");
  auto u32 = [&](size_t o) { uint32_t v; memcpy(&v, d + at + o, 4); return size_t(v); };
  auto u16 = [&](size_t o) { uint16_t v; memcpy(&v, d + at + o, 2); return int(v); };
  const size_t pal_len = u32(4), img_len = u32(8), img = at + u16(12), pal = img + img_len;
  const int colors = u16(14), ptype = d[at + 18], type = d[at + 19];
  Image o; o.w = u16(20); o.h = u16(22);
  if (o.w < 1 || o.h < 1 || o.w > 4096 || o.h > 4096 || img > n || img_len > n - img || pal_len > n - pal) throw std::runtime_error("bad texture header");
  const size_t count = size_t(o.w) * o.h; o.rgba.resize(count * 4);
  if (type < 4) {
    const size_t s = texel_size(type); if (count * s > img_len) throw std::runtime_error("texture is cut short");
    for (size_t i = 0; i < count; ++i) texel(d + img + i * s, type, &o.rgba[i * 4]);
    return o;
  }
  if (type > 5) throw std::runtime_error("unknown texture type");
  const int need = type == 4 ? 16 : 256; const size_t ps = texel_size(ptype & 0x3f);
  if ((type == 4 ? (count + 1) / 2 : count) > img_len || colors < 1 || size_t(std::min(colors, need)) * ps > pal_len) throw std::runtime_error("texture is cut short");
  // Sheets carry several palettes, and a table (user data "SoA") that says which one belongs to which area.
  const int banks = std::max(1, colors / need);
  std::vector<uint8_t> table(size_t(banks) * need * 4), bank;
  for (int b = 0; b < banks; ++b) for (int i = 0; i < std::min(colors, need); ++i) {
    int k = i; if (type == 5 && !(ptype & 0x80)) k = (i & ~0x18) | (i & 8) << 1 | (i & 16) >> 1;  // PS2 palette order
    k += b * need;
    if (k < colors && (k + 1u) * ps <= pal_len) texel(d + pal + k * ps, ptype & 0x3f, &table[size_t(b * need + i) * 4]);
  }
  constexpr size_t kUser = 48, kHead = 48, kArea = 48;
  const size_t user_end = img - at;
  if (banks > 1 && banks <= 256 && user_end <= n - at && user_end >= kUser + kHead && memcmp(d + at + kUser, "SoA", 4) == 0) {
    bank.assign(count, 0);
    const size_t areas = std::min(u32(kUser + 8), (user_end - kUser - kHead) / kArea);
    for (size_t a = 0; a < areas; ++a) {
      const size_t q = kUser + kHead + a * kArea;
      const int x0 = u16(q + 4) / 16, y0 = u16(q + 6) / 16, x1 = std::min(o.w, (u16(q + 8) + 15) / 16), y1 = std::min(o.h, (u16(q + 10) + 15) / 16);
      const int b = u16(q + 28), bits = u16(q + 30);
      if (b >= banks || bits != (type == 4 ? 4 : 8) || x0 >= x1) continue;
      for (int y = y0; y < y1; ++y) memset(&bank[size_t(y) * o.w + x0], b, size_t(x1 - x0));
    }
  }
  for (size_t i = 0; i < count; ++i) {
    const int c = type == 5 ? d[img + i] : (d[img + i / 2] >> (4 * (i & 1))) & 15;
    memcpy(&o.rgba[i * 4], &table[size_t((bank.empty() ? 0 : bank[i]) * need + c) * 4], 4);
  }
  return o;
}
