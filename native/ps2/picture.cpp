// 2D pictures. The game's loader accepts PS2 (TIM2) pictures as they are; these are the exceptions.
#include <cstring>
#include <stdexcept>
#include "../render/tim2.h"
#include "convert.h"
namespace ps2 {
// 8x16 letters, 16 per row. The PC sheet leaves a one pixel border left and right of each letter.
Bytes convert_font(const Bytes& in) {
  const Image im = decode_tim2(in.data(), in.size());
  if (im.w != 128 || im.h < 16 || im.h > 256) throw std::runtime_error("unexpected font size " + std::to_string(im.w) + "x" + std::to_string(im.h));
  constexpr int kW = 256, kH = 256;
  Bytes o(18 + kW * kH * 4, 0);  // 32-bit TGA, first row on top
  o[2] = 2; o[13] = kW >> 8; o[15] = kH >> 8; o[16] = 32; o[17] = 0x28;
  for (int y = 0; y < im.h; ++y) for (int x = 0; x < 128; ++x) {
    const uint8_t* s = &im.rgba[size_t(y * 128 + x) * 4]; uint8_t* d = &o[18 + size_t(y * kW + x / 8 * 10 + 1 + x % 8) * 4];
    d[0] = s[2]; d[1] = s[1]; d[2] = s[0]; d[3] = s[3];
  }
  return o;
}
// The palettes of a TIM2 picture on their own (Sony's .CL2 layout).
Bytes extract_palettes(const Bytes& in) {
  if (in.size() < 0x40 || memcmp(in.data(), "TIM2", 4) != 0) throw std::runtime_error("not a TIM2 texture");
  const size_t at = in[5] ? 0x80 : 0x10; if (at + 0x30 > in.size()) throw std::runtime_error("texture is cut short");
  uint32_t pal, img; uint16_t head, colors;
  memcpy(&pal, &in[at + 4], 4); memcpy(&img, &in[at + 8], 4); memcpy(&head, &in[at + 12], 2); memcpy(&colors, &in[at + 14], 2);
  const size_t src = at + head + size_t(img);
  if (src > in.size() || pal > in.size() - src || (in[at + 18] & 0x3f) != 3 || size_t(colors) * 4 > pal || colors > 5000) throw std::runtime_error("unexpected palette");
  Bytes o(0x40); memcpy(o.data(), in.data(), 16); o[5] = 0; o[6] = 1; o[7] = 0;
  memcpy(&o[0x10], &in[at], 0x30);
  const uint32_t total = 0x30 + pal, none = 0; const uint16_t h = 0x30;
  memcpy(&o[0x10], &total, 4); memcpy(&o[0x18], &none, 4); memcpy(&o[0x1c], &h, 2);
  o.insert(o.end(), in.begin() + src, in.begin() + src + pal);
  return o;
}
}  // namespace ps2
