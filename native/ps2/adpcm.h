// The PS2 sound chip's compressed samples: 16 bytes give 28 samples.
#pragma once
#include <cstdint>
namespace ps2 {
struct Adpcm {
  int a = 0, b = 0;
  void frame(const uint8_t* in, int16_t* out, int step = 1) {
    static constexpr int k[5][2] = {{0, 0}, {60, 0}, {115, -52}, {98, -55}, {122, -60}};
    const int shift = in[0] & 15, f = in[0] >> 4 > 4 ? 0 : in[0] >> 4;
    for (int i = 0; i < 28; ++i) {
      const int n = i & 1 ? in[2 + i / 2] >> 4 : in[2 + i / 2] & 15;
      int v = (int16_t(n << 12) >> (shift > 12 ? 9 : shift)) + ((a * k[f][0] + b * k[f][1] + 32) >> 6);
      v = v > 32767 ? 32767 : v < -32768 ? -32768 : v;
      b = a; a = v; out[i * step] = int16_t(v);
    }
  }
};
// Music file: "PS2A", rate, frames per channel, first frame of the loop (0xffffffff = plays once), then 16 bytes left, 16 right, ...
constexpr uint32_t kTrackHeader = 64;
}  // namespace ps2
