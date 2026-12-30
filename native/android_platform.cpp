#include <unistd.h>
// Android platform layer for the Chaos Legion core.
// File access, timing, logging, random numbers. Drawing, sound, pad and start-up are in game/.
// Video is not implemented yet (it reports failure and the game skips it).
#include <android/log.h>
#include <dirent.h>
#include <strings.h>
#include <time.h>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>
#include "cl_globals.h"
#include "cl_platform.h"
#include "cl_types.h"
#include "android_platform.h"
extern "C" int sceClibPrintf(const char* fmt, ...);
#include "game/game.h"
#ifdef LEGION_TESTING
#include "game/autopilot.h"
#endif

namespace {
std::mutex g_root_mutex;
std::string g_root;       // game data: phone storage or SD card
std::string g_save_root;  // saves: always phone storage, so removing the card keeps them
std::atomic<uint16_t> g_buttons{0};              // PS2 layout, 1 = pressed
std::atomic<uint32_t> g_sticks{0x80808080U};     // rx, ry, lx, ly (low byte first)

// Folder listings are remembered, because the game opens many small files and card storage lists slowly.
std::unordered_map<std::string, std::vector<std::string>> g_listings;  // guarded by g_root_mutex
std::unordered_map<FILE*, std::string> g_writing;  // guarded by g_root_mutex
std::vector<std::string> listing(const std::string& dir) {
  std::lock_guard<std::mutex> l(g_root_mutex);
  auto it = g_listings.find(dir);
  if (it != g_listings.end()) return it->second;
  std::vector<std::string> names;
  if (DIR* d = opendir(dir.c_str())) {
    while (dirent* e = readdir(d)) names.push_back(e->d_name);
    closedir(d);
  }
  if (dir.compare(0, g_save_root.size(), g_save_root) != 0) g_listings[dir] = names;  // saves change
  return names;
}
// PC paths use '\' and mixed case; Android storage may be case-sensitive.
std::string resolve(const char* path) {
  std::string p = path;
  for (char& c : p) if (c == '\\') c = '/';
  while (p.compare(0, 2, "./") == 0) p.erase(0, 2);
  std::string cur;
  {
    // CL_UD*.DAT are the files the game writes: save slots, system and pad settings.
    std::lock_guard<std::mutex> l(g_root_mutex);
    cur = strncasecmp(p.c_str(), "CL_UD", 5) == 0 ? g_save_root : g_root;
  }
  size_t pos = 0;
  while (pos < p.size()) {
    size_t end = p.find('/', pos);
    if (end == std::string::npos) end = p.size();
    const std::string part = p.substr(pos, end - pos);
    pos = end + 1;
    if (part.empty() || part == ".") continue;
    if (part == "..") return std::string();      // never leave the data folder
    std::string found = part;
    for (const std::string& name : listing(cur)) {
      if (part == name) { found = part; break; }
      if (strcasecmp(name.c_str(), part.c_str()) == 0) found = name;
    }
    cur += "/" + found;
  }
  return cur;
}
FILE* open_in_root(const char* path, const char* mode) {
  if (!path || !*path) return nullptr;
  const std::string full = resolve(path);
  return full.empty() ? nullptr : fopen(full.c_str(), mode);
}
int64_t now_ns() {
  timespec ts{};
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return int64_t(ts.tv_sec) * 1000000000LL + ts.tv_nsec;
}
void* const kInvalid = reinterpret_cast<void*>(static_cast<intptr_t>(-1));
bool valid(void* h) { return h && h != kInvalid; }
uint32_t g_seed = 1;
}  // namespace

void android_platform_set_roots(const char* data_dir, const char* save_dir) {
  std::lock_guard<std::mutex> l(g_root_mutex);
  g_root = data_dir;
  g_save_root = save_dir;
  g_listings.clear();
}
// START reaches the game one picture late, so that the picture before a pause can be kept (window.cpp).
static std::atomic<bool> g_start_hit{false}, g_start_seen{false};
bool android_platform_start_seen() { const bool hit = g_start_hit.exchange(false); return g_start_seen = hit || (g_buttons & 8); }
void android_platform_set_pad(uint16_t buttons, uint8_t lx, uint8_t ly, uint8_t rx, uint8_t ry) {
  g_buttons = buttons;
  if (buttons & 8) g_start_hit = true;
  g_sticks = uint32_t(rx) | uint32_t(ry) << 8 | uint32_t(lx) << 16 | uint32_t(ly) << 24;
}

std::string android_platform_save_root() { std::lock_guard<std::mutex> l(g_root_mutex); return g_save_root; }
std::string android_platform_data_root() { std::lock_guard<std::mutex> l(g_root_mutex); return g_root; }
AndroidPad android_platform_get_pad() {
  const uint32_t s = g_sticks.load();
  return {uint16_t((g_buttons.load() & ~8) | (g_start_seen ? 8 : 0)), uint8_t(s >> 16), uint8_t(s >> 24), uint8_t(s), uint8_t(s >> 8)};
}

namespace cl_decomp {
void* cl_plat_create_mutex(const char*, bool* exists) {
  static int token;
  if (exists) *exists = false;
  return &token;
}
void cl_plat_close_handle(void*) {}
int cl_plat_message_box(void*, const char* text, const char* caption, uint32_t) {
  cl_plat_log("[%s] %s", caption ? caption : "", text ? text : "");
  return 1;
}
uint32_t cl_plat_get_ticks_ms() { return static_cast<uint32_t>(now_ns() / 1000000); }
void cl_plat_log(const char* fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  __android_log_vprint(ANDROID_LOG_INFO, "ChaosLegion", fmt, ap);
  va_end(ap);
}
void cl_plat_crt_srand(uint32_t seed) { g_seed = seed; }
int32_t cl_plat_crt_rand() {  // Microsoft C runtime generator, as the PC game used
  g_seed = g_seed * 214013U + 2531011U;
  return static_cast<int32_t>((g_seed >> 16) & 0x7fffU);
}
bool cl_plat_query_perf_freq(int64_t* f) { if (f) *f = 1000000000LL; return true; }
bool cl_plat_query_perf_counter(int64_t* c) { if (c) *c = now_ns(); return true; }

void* cl_plat_file_open_read(const char* p) { return open_in_root(p, "rb"); }
FILE* cl_plat_file_open_read_stdio(const char* p) { return open_in_root(p, "rb"); }
// Saves are written beside the old file and swapped in when complete, so a phone that dies halfway keeps the old save.
void* cl_plat_file_open_write(const char* p) {
  const std::string full = p && *p ? resolve(p) : std::string(); if (full.empty()) return nullptr;
  FILE* f = fopen((full + ".new").c_str(), "wb"); if (!f) return nullptr;
  std::lock_guard<std::mutex> l(g_root_mutex); g_writing[f] = full; return f;
}
void* cl_plat_file_open_mode(const char* p, uint32_t access, uint32_t creation) {
  // creation: 1 new file only, 2 always start empty, 3 existing file only, 4 existing or new, 5 empty an existing one
#ifdef LEGION_TESTING
  if ((access & 0x40000000U) && autopilot_is_test()) { sceClibPrintf("test run, not opened for writing: %s", p ? p : ""); FILE* r = creation == 3U ? open_in_root(p, "rb") : nullptr; return r ? r : kInvalid; }
#endif
  FILE* f = open_in_root(p, access & 0x40000000U ? "r+b" : "rb");
  if (creation == 1U && f) { fclose(f); return kInvalid; }
  if (access & 0x40000000U) {
    const bool existed = f != nullptr;
    if (f && (creation == 2U || creation == 5U)) { fclose(f); f = nullptr; }
    if (!f && (existed || creation == 1U || creation == 2U || creation == 4U)) f = open_in_root(p, "w+b");
  }
  return f ? f : kInvalid;
}
uint32_t cl_plat_file_size(void* h) {
  if (!valid(h)) return 0xffffffffU;
  FILE* f = static_cast<FILE*>(h);
  const long cur = ftell(f);
  fseek(f, 0, SEEK_END);
  const long size = ftell(f);
  fseek(f, cur, SEEK_SET);
  return size < 0 ? 0xffffffffU : static_cast<uint32_t>(size);
}
bool cl_plat_file_read(void* h, void* dst, uint32_t n, uint32_t* out) {
  const size_t got = valid(h) ? fread(dst, 1, n, static_cast<FILE*>(h)) : 0;
  if (out) *out = static_cast<uint32_t>(got);
  return valid(h) && got == n;
}
bool cl_plat_file_write(void* h, const void* src, uint32_t n, uint32_t* out) {
  const size_t put = valid(h) ? fwrite(src, 1, n, static_cast<FILE*>(h)) : 0;
  if (out) *out = static_cast<uint32_t>(put);
  return valid(h) && put == n;
}
bool cl_plat_file_close(void* h) {
  if (!valid(h)) return false;
  FILE* f = static_cast<FILE*>(h); std::string full;
  { std::lock_guard<std::mutex> l(g_root_mutex); auto it = g_writing.find(f); if (it != g_writing.end()) { full = it->second; g_writing.erase(it); } }
  if (full.empty()) return fclose(f) == 0;
  bool ok = !ferror(f) && fflush(f) == 0; const long size = ftell(f); if (ok) fsync(fileno(f));
  ok = fclose(f) == 0 && ok; const std::string tmp = full + ".new";
#ifdef LEGION_TESTING
  if (autopilot_is_test() && full.find("debug_error") == std::string::npos) {  // a test must never replace a real save
    remove(tmp.c_str()); sceClibPrintf("test run, not kept: %s, %ld bytes", full.substr(full.rfind('/') + 1).c_str(), size); return ok;
  }
#endif
  ok = ok && rename(tmp.c_str(), full.c_str()) == 0; if (!ok) remove(tmp.c_str());
  sceClibPrintf("saved %s, %ld bytes, %s", full.substr(full.rfind('/') + 1).c_str(), size, ok ? "ok" : "FAILED");
  return ok;
}

int32_t cl_plat_show_cursor(bool) { return 1; }
int32_t cl_plat_get_system_metrics(int32_t i) { return i == 0x33 ? 0 : (i == 1 ? 480 : 640); }
void cl_plat_post_quit_message(void*, int32_t) { game_request_quit(); }
void cl_plat_sleep_ms(uint32_t ms) {
  timespec ts{static_cast<time_t>(ms / 1000), static_cast<long>(ms % 1000) * 1000000L};
  nanosleep(&ts, nullptr);
}

// --- Windows-only services the PC build used; no Android equivalent needed ---
int32_t cl_plat_dsound_create8(void** o) { if (o) *o = nullptr; return -1; }
uint32_t cl_plat_create_semaphore(int32_t, int32_t) { return 0; }
uint32_t cl_plat_wait_single(uint32_t, uint32_t) { return 0; }
int32_t cl_plat_release_semaphore(uint32_t, int32_t) { return 1; }
uint32_t cl_plat_create_event() { return 0; }
int32_t cl_plat_reset_event(uint32_t) { return 1; }
int32_t cl_plat_pulse_event(uint32_t) { return 1; }
uint32_t cl_plat_wait_multiple(uint32_t, const uint32_t*, int32_t, uint32_t) { return 0; }
int32_t cl_plat_begin_thread(uint32_t) { return -1; }
int32_t cl_plat_get_cwd(char* b, int32_t n) { if (b && n > 0) b[0] = 0; return 0; }
void cl_plat_delete_gdi_object(uint32_t) {}
void cl_plat_send_close(uint32_t) {}
void cl_plat_set_window_pos(uint32_t, int32_t, int32_t, int32_t, int32_t, int32_t, uint32_t) {}
uint32_t cl_plat_get_class_cursor(uint32_t) { return 0; }
void cl_plat_get_window_rect(uint32_t, int32_t r[4]) { if (r) memset(r, 0, 16); }
void cl_plat_get_client_rect(uint32_t, int32_t r[4]) { if (r) memset(r, 0, 16); }
void cl_plat_adjust_window_rect(int32_t[4], uint32_t, int32_t) {}
void cl_plat_move_window(uint32_t, int32_t, int32_t, int32_t, int32_t, int32_t) {}
int32_t cl_plat_select_device_dialog(void*, uint32_t) { return 0; }
void cl_plat_destroy_window_and_quit(uint32_t) {}
void cl_plat_set_cursor(uint32_t) {}
void cl_plat_track_popup_menu(uint32_t, int32_t, int32_t) {}
void cl_plat_get_client_cursor_pos(uint32_t, int32_t p[2]) { if (p) p[0] = p[1] = 0; }
intptr_t cl_plat_def_window_proc(uint32_t, uint32_t, uintptr_t, intptr_t) { return 0; }
int32_t cl_plat_get_icon_info(uint32_t, uint32_t*) { return 0; }
int32_t cl_plat_get_bitmap_dims(uint32_t, int32_t*, int32_t*) { return 0; }
int32_t cl_plat_get_dibits32(uint32_t, uint32_t, uint32_t, uint32_t*) { return 0; }
void cl_plat_create_d3d_window(void*, void*) {}
void cl_plat_setup_app_window(void*, void*) {}
void cl_plat_show_update_window(uint32_t) {}
void cl_plat_co_uninit() {}
int32_t cl_plat_peek_msg(int32_t, uint32_t*) { return -1; }
void cl_plat_dispatch_msg(uint32_t, const uint32_t*) {}
uint32_t cl_plat_mm_timer_start(uint32_t, uintptr_t) { return 1; }
uint32_t cl_plat_mm_timer_stop(uint32_t) { return 0; }
int32_t cl_plat_dinput8_create(void** o, int32_t* hr) { if (o) *o = nullptr; if (hr) *hr = 0; return 0; }
void cl_plat_post_close(uint32_t) {}
}  // namespace cl_decomp
