#pragma once
#include <cstdint>
#include <string>
struct AndroidPad { uint16_t buttons; uint8_t lx, ly, rx, ry; };  // buttons in PS2 order, 1 = pressed
void android_platform_set_roots(const char* data_dir, const char* save_dir);
std::string android_platform_save_root();
std::string android_platform_data_root();
void android_platform_set_pad(uint16_t buttons, uint8_t lx, uint8_t ly, uint8_t rx, uint8_t ry);
AndroidPad android_platform_get_pad();
