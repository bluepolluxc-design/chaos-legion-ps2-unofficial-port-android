#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>
struct Image { int w = 0, h = 0; std::vector<uint8_t> rgba; };
// Decodes the first picture of a PS2 TIM2 file. Throws std::runtime_error on bad data.
Image decode_tim2(const uint8_t* data, size_t size);
