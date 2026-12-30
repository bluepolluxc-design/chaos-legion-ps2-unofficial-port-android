// Finds LEGION.IDX/DAT inside a disc image (or a folder) and writes the converted files.
#include "convert.h"
#include <dirent.h>
#include <sys/stat.h>
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <memory>
#include <stdexcept>
namespace ps2 {
namespace {
enum class Kind { Raw, Stage, Model, Font, Palettes, Strips };
struct Name { const char* path; int entry; Kind kind; };
const Name kNames[] = {
#include "names_slus20695.inc"
#include "pictures_slus20695.inc"
{"TIM/COCK/CCFNT00.tga", 921, Kind::Font},
{"TIM/INTER/IFT00_04.tga", 1027, Kind::Font},
{"TIM/PERM_CL8.cl2", 773, Kind::Palettes},
{"TIM/PERM_CL4.cl2", 774, Kind::Palettes},
{"TIM/MES_ZK/MES_ZK", 1008, Kind::Strips},
{"TIM/MES_AR/MES_AR", 1009, Kind::Strips},
};
constexpr uint32_t kSector = 2048;
struct Src {
  FILE* f = nullptr; uint64_t base = 0, size = 0;
  void read(uint64_t off, void* dst, size_t n) const {
    if (off + n > size) throw std::runtime_error("read past the end of the file");
    if (fseeko(f, static_cast<off_t>(base + off), SEEK_SET) != 0 || fread(dst, 1, n, f) != n) throw std::runtime_error("could not read the disc image");
  }
};
struct Closer { void operator()(FILE* f) const { if (f) fclose(f); } };
using File = std::unique_ptr<FILE, Closer>;
File open_file(const std::string& p, Src& s) {
  File f(fopen(p.c_str(), "rb")); if (!f) return f;
  fseeko(f.get(), 0, SEEK_END); s = Src{f.get(), 0, static_cast<uint64_t>(ftello(f.get()))}; return f;
}
uint32_t le32(const uint8_t* p);
// One TIM2 file with many pictures, made into files with one picture each.
std::vector<Bytes> split_pictures(const Bytes& in) {
  if (in.size() < 64 || memcmp(in.data(), "TIM2", 4) != 0) throw std::runtime_error("not a picture");
  const size_t count = in[6] | in[7] << 8; size_t at = in[5] ? 128 : 16; std::vector<Bytes> out;
  for (size_t i = 0; i < count; ++i) {
    if (at + 48 > in.size()) throw std::runtime_error("the pictures are cut short");
    const uint32_t size = le32(&in[at]); if (size < 48 || size > in.size() - at) throw std::runtime_error("the pictures are cut short");
    Bytes b(in.begin(), in.begin() + 16); b[5] = 0; b[6] = 1; b[7] = 0;
    b.insert(b.end(), in.begin() + long(at), in.begin() + long(at + size)); out.push_back(std::move(b)); at += size;
  }
  return out;
}
uint32_t le32(const uint8_t* p) { uint32_t v; memcpy(&v, p, 4); return v; }
// Looks through the root folder of an ISO 9660 image.
bool iso_find(const Src& iso, const char* want, Src& out) {
  uint8_t pvd[kSector]; iso.read(16ull * kSector, pvd, kSector);
  if (pvd[0] != 1 || memcmp(pvd + 1, "CD001", 5) != 0) throw std::runtime_error("this is not a disc image (.iso)");
  const uint64_t at = uint64_t(le32(pvd + 156 + 2)) * kSector; const uint32_t len = le32(pvd + 156 + 10);
  if (len > (1u << 20)) throw std::runtime_error("unexpected disc folder size");
  Bytes d(len); iso.read(at, d.data(), len);
  for (size_t o = 0; o + 33 < len;) {
    const uint8_t n = d[o]; if (n == 0) { o = (o / kSector + 1) * kSector; continue; }
    const uint8_t ln = d[o + 32]; if (n < 34 || o + n > len || 33u + ln > n) throw std::runtime_error("damaged disc folder");
    std::string nm(reinterpret_cast<char*>(&d[o + 33]), ln); nm = nm.substr(0, nm.find(';'));
    if (!(d[o + 25] & 2) && nm == want) {
      out = Src{iso.f, iso.base + uint64_t(le32(&d[o + 2])) * kSector, le32(&d[o + 10])};
      if (out.base + out.size > iso.base + iso.size) throw std::runtime_error("the disc image is cut short");
      return true;
    }
    o += n;
  }
  return false;
}
bool ends_iso(const std::string& s) { if (s.size() < 4) return false; std::string e = s.substr(s.size() - 4); for (auto& c : e) c = static_cast<char>(tolower(static_cast<unsigned char>(c))); return e == ".iso"; }
void make_parents(const std::string& p) { for (size_t i = 1; i < p.size(); ++i) if (p[i] == '/') mkdir(p.substr(0, i).c_str(), 0775); }
void write_file(const std::string& path, const Bytes& b) {
  make_parents(path); const std::string tmp = path + ".part";
  File f(fopen(tmp.c_str(), "wb")); if (!f) throw std::runtime_error("could not create " + path);
  const bool ok = fwrite(b.data(), 1, b.size(), f.get()) == b.size() && fflush(f.get()) == 0; f.reset();
  if (!ok || rename(tmp.c_str(), path.c_str()) != 0) { remove(tmp.c_str()); throw std::runtime_error("could not write " + path + " (is the storage full?)"); }
}
// The English texts: 1523 pictures in one file (IHE.DAT), in the order of the PC game's own list of names.
struct Texts { const char* name; int count, digits; };
constexpr Texts kTexts[] = {{"AC_AC", 10, 2}, {"AC_ARL", 13, 2}, {"AC_BML", 13, 2}, {"AC_GIL", 13, 2}, {"AC_NJL", 14, 2}, {"AC_PWL", 13, 2}, {"AC_SG", 28, 2},
  {"AC_SHL", 13, 2}, {"AC_SWL", 13, 2}, {"Etc_", 32, 3}, {"Ims_", 720, 3}, {"ITM_", 65, 2}, {"Mc_", 42, 3}, {"Opt_", 128, 3}, {"Over_", 16, 3}, {"Paus_", 128, 3},
  {"Rlt_", 64, 3}, {"Tit_", 35, 3}, {"ttrl_i", 54, 2}, {"ttrl_m", 54, 2}, {"ttrl_sys", 1, 0}, {"ttrl_t", 54, 2}};
struct Run { int count; uint32_t size; };
constexpr Run kTextSizes[] = {{130, 38912}, {752, 34816}, {65, 38912}, {413, 34816}, {54, 67584}, {54, 34816}, {1, 133120}, {54, 6144}};
constexpr uint32_t kTextSector = 2056318;
// The 17 videos are copied as they are; video/movie_player.cpp plays them. Same order as the PC game's list.
struct Video { const char* name; uint32_t sector, size; };
constexpr Video kVideos[] = {{"PROLOGUE", 1751267, 101826564}, {"GEI", 1432540, 22446084}, {"SCENE01", 1443501, 119128068}, {"SCENE02", 1501670, 82575364}, {"SCENE03", 1541991, 144097284}, {"SCENE04", 1612352, 75104260}, {"SCENE05", 1649025, 171343876}, {"SCENE06", 1732690, 38043652}, {"SCENE07", 1019158, 24461316}, {"SCENE08", 1031103, 201850884}, {"SCENE09", 1129664, 131923972}, {"SCENE10", 1194081, 225689604}, {"SIELA", 1304282, 11550724}, {"EPILOGUE", 1309923, 251117572}, {"CAPROGO", 977171, 76709892}, {"TITLE", 1800988, 8257540}, {"CAPROGO2", 1015005, 8503300}};
}  // namespace

Report convert_disc(const std::string& source, const std::string& out_dir, const Progress& progress) {
  Report r; Src iso, idx, dat, exe; File f0, f1;
  if (ends_iso(source)) {
    f0 = open_file(source, iso); if (!f0) throw std::runtime_error("could not open " + source);
    if (!iso_find(iso, "LEGION.IDX", idx) || !iso_find(iso, "LEGION.DAT", dat)) throw std::runtime_error("LEGION.IDX and LEGION.DAT are not on this disc");
    if (!iso_find(iso, "SLUS_206.95", exe)) throw std::runtime_error("only the USA version (SLUS-20695) is supported so far");
  } else {
    f0 = open_file(source + "/LEGION.IDX", idx); f1 = open_file(source + "/LEGION.DAT", dat);
    if (!f0 || !f1) throw std::runtime_error("LEGION.IDX and LEGION.DAT not found in " + source);
  }
  if (idx.size > (1u << 20) || idx.size < 4) throw std::runtime_error("unexpected LEGION.IDX size");
  if (idx.size / 4 != 3119) throw std::runtime_error("LEGION.IDX is not from the USA version (SLUS-20695)");
  std::vector<uint32_t> start(idx.size / 4); idx.read(0, start.data(), start.size() * 4);
  std::vector<uint32_t> sorted; for (uint32_t s : start) if (s != 0xffffffffu) sorted.push_back(s);
  std::sort(sorted.begin(), sorted.end());
  // Sound lies outside the disc's file list, so it is read by sector.
  std::vector<std::pair<uint32_t, Src>> pieces; std::vector<File> open;
  if (iso.f) pieces.push_back({0, iso});
  else if (DIR* d = opendir(source.c_str())) {
    while (dirent* e = readdir(d)) {
      unsigned at = 0; char end = 0; if (sscanf(e->d_name, "DISC_%u.BI%c", &at, &end) != 2 || end != 'N') continue;
      Src s; File f = open_file(source + "/" + e->d_name, s); if (f) { pieces.push_back({at, s}); open.push_back(std::move(f)); }
    }
    closedir(d);
  }
  int texts = 0; if (!pieces.empty()) for (const Run& t : kTextSizes) texts += t.count;
  const int sounds = pieces.empty() ? 0 : sound_count();
  const int total = static_cast<int>(sizeof(kNames) / sizeof(kNames[0])) + sounds + texts + (pieces.empty() ? 0 : int(sizeof(kVideos) / sizeof(kVideos[0]))); int done = 0;
  for (const Name& n : kNames) {
    if (progress) progress(done, total, n.path);
    ++done;
    if (n.entry < 0 || size_t(n.entry) >= start.size() || start[n.entry] == 0xffffffffu) { ++r.skipped; continue; }
    try {
      const uint64_t a = uint64_t(start[n.entry]) * kSector; auto it = std::upper_bound(sorted.begin(), sorted.end(), start[n.entry]);
      const uint64_t e = it == sorted.end() ? dat.size : uint64_t(*it) * kSector;
      if (e <= a || e - a > (64u << 20)) throw std::runtime_error("unexpected entry size");
      Bytes b(e - a); dat.read(a, b.data(), b.size());
      if (n.kind == Kind::Strips) {  // the lines shown during play, such as "Destroy the target!"
        int k = 0; for (const Bytes& one : split_pictures(b)) { write_file(out_dir + "/" + n.path + std::to_string(++k) + ".tga", one); }
        ++r.written; continue;
      }
      const bool picture = strstr(n.path, ".tga") || strstr(n.path, ".cl2"), map = strstr(n.path, ".BIN") != nullptr;
      if (picture ? memcmp(b.data(), "TIM2", 4) != 0 : !map && std::all_of(b.begin(), b.begin() + 16, [](uint8_t c) { return c == 0; })) throw std::runtime_error("the entry is empty; is the copy complete?");
      if (n.kind == Kind::Model) b = convert_model(b, &r.mesh); else if (n.kind == Kind::Stage) b = convert_stage(b, &r.mesh);
      else if (n.kind == Kind::Font) b = convert_font(b); else if (n.kind == Kind::Palettes) b = extract_palettes(b);
      write_file(out_dir + "/" + n.path, b); ++r.written;
    } catch (const std::exception& x) { ++r.failed; r.log += std::string(n.path) + " (" + std::to_string(n.entry) + "): " + x.what() + "\n"; }
  }
  if (sounds) {
    const auto read = [&](uint32_t sector, uint32_t size) {
      for (auto& p : pieces) if (sector >= p.first && uint64_t(sector - p.first) * kSector + size <= p.second.size) { Bytes b(size); p.second.read(uint64_t(sector - p.first) * kSector, b.data(), size); return b; }
      throw std::runtime_error("this part of the disc is missing");
    };
    convert_sound(read, [&](const char* n, const Bytes& b) { write_file(out_dir + "/" + n, b); ++r.written; },
                  [&](const char* n, const std::exception* e) { ++done; if (e) { ++r.failed; r.log += std::string(n) + ": " + e->what() + "\n"; } if (progress) progress(done, total, n); }, &r.sound);
    uint32_t at = 0; int run = 0, left = kTextSizes[0].count;
    for (const Texts& t : kTexts) for (int i = 0; i < t.count; ++i) {
      char n[64]; if (t.digits) snprintf(n, sizeof n, "IHT/%s%0*d.tga", t.name, t.digits, i); else snprintf(n, sizeof n, "IHT/%s.tga", t.name);
      if (left == 0) left = kTextSizes[++run].count;
      const uint32_t size = kTextSizes[run].size; --left;
      try {
        const Bytes b = read(kTextSector + at / kSector, size); if (memcmp(b.data(), "TIM2", 4)) throw std::runtime_error("not a picture");
        write_file(out_dir + "/" + n, b); ++r.written;
      } catch (const std::exception& e) { ++r.failed; if (r.log.size() < 4000) r.log += std::string(n) + ": " + e.what() + "\n"; }
      at += size; ++done; if (progress && done % 16 == 0) progress(done, total, n);
    }
    for (const Video& v : kVideos) {
      const std::string name = std::string("MOVIE/") + v.name + ".pss", path = out_dir + "/" + name; ++done; if (progress) progress(done, total, name.c_str());
      struct stat st; if (stat(path.c_str(), &st) == 0 && uint64_t(st.st_size) == v.size) { ++r.written; continue; }  // 1.6 GB in all, so not copied twice
      constexpr uint32_t kStep = 4u << 20; FILE* f = nullptr;
      try {
        for (uint32_t o = 0; o < v.size; o += kStep) {
          const Bytes b = read(v.sector + o / kSector, std::min(kStep, v.size - o));
          if (!f) { write_file(path, b); f = fopen(path.c_str(), "ab"); if (!f) throw std::runtime_error("cannot be written"); }
          else if (fwrite(b.data(), 1, b.size(), f) != b.size()) throw std::runtime_error("cannot be written, is the storage full?");
        }
        const int bad = fclose(f); f = nullptr; if (bad) throw std::runtime_error("cannot be written, is the storage full?");
        ++r.written;
      } catch (const std::exception& e) {
        if (f) { fclose(f); remove(path.c_str()); }
        if (iso.f) ++r.failed;
        r.log += name + ": " + e.what() + "\n";
      }
    }
  } else r.log += "Sound, texts and videos were not converted: they need the .iso file.\n";
  if (progress) progress(total, total, "");
  return r;
}
}  // namespace ps2
