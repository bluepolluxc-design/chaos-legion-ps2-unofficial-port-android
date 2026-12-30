// Converts data from a PS2 Chaos Legion disc image (USA, SLUS-20695) into the
// files the decompiled PC code loads. No game data is contained in this code.
#pragma once
#include <cstdint>
#include <exception>
#include <functional>
#include <string>
#include <vector>
namespace ps2 {
using Bytes = std::vector<uint8_t>;
struct MeshStats { uint32_t pieces = 0, strips = 0, triangles = 0, vertices = 0, unread_bytes = 0; };
// Both throw std::runtime_error with a readable message on unexpected data.
Bytes convert_model(const Bytes& in, MeshStats* st);
Bytes convert_stage(const Bytes& in, MeshStats* st);
Bytes convert_font(const Bytes& in);
Bytes extract_palettes(const Bytes& in);
std::vector<Bytes> effect_pictures(const Bytes& perm_cl4);
// Adds the PC version's extra effect pictures to a data folder; returns how many were written (0 if already there).
int add_effect_pictures(const std::string& data_dir);
struct SoundStats { int waves = 0, requests = 0, random = 0, sequences = 0, cut_loops = 0, echo = 0, too_loud = 0; };
Bytes convert_bank(const Bytes& hd, const Bytes& bd, const Bytes& tq, SoundStats* st);
Bytes convert_track(const Bytes& in, int channels, int first, int rate, int loop);
int sound_count();
void convert_sound(const std::function<Bytes(uint32_t sector, uint32_t size)>& read, const std::function<void(const char*, const Bytes&)>& write,
                   const std::function<void(const char*, const std::exception*)>& done, SoundStats* st);
struct Report { int written = 0, failed = 0, skipped = 0; MeshStats mesh; SoundStats sound; std::string log; };
using Progress = std::function<void(int done, int total, const char* name)>;
// source: the .iso file, or a folder holding LEGION.IDX and LEGION.DAT. Sound is not in those two: from a folder it is
// only made if DISC_<first sector>.BIN pieces of the disc are there too.
Report convert_disc(const std::string& source, const std::string& out_dir, const Progress& progress);
}
