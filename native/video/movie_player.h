// Plays the PS2 disc's videos (MPEG-2 program streams with Sony's sound inside).
#pragma once
#include <cstdint>
#include <vector>
bool movie_open(const char* path, bool loop, bool silent);
void movie_close();
bool movie_active();                 // false once the last picture was shown
const uint8_t* movie_picture(int* w, int* h);  // NV12, only when a new picture is due; valid until the next call
uint64_t movie_time_ms();
void movie_mix(int16_t* stereo, int frames, int rate);  // adds the sound; called by the sound output
