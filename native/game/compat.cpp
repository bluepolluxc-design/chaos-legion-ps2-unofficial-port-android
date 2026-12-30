#include <mutex>
#include <string>
#include <ctime>
#include <sys/stat.h>
#include "android_platform.h"
// Android implementation of compat/vita_compat.h.
#include "vita_compat.h"
#ifdef __ANDROID__
#include <SLES/OpenSLES.h>
#include <SLES/OpenSLES_Android.h>
#include <android/log.h>
#endif
#include <fcntl.h>
#include <pthread.h>
#include <time.h>
#include <unistd.h>
#include <condition_variable>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include "android_platform.h"
#include "vita_cpu_placement.h"
#include "video/movie_player.h"

// The phone's own log is soon overwritten by other apps, so the game's lines also go to play-log.txt next to the game files.
static void keep_line(const char* line) {
  static std::mutex m; static FILE* f; static bool tried; static long size;
  std::lock_guard<std::mutex> l(m);
  timespec t; clock_gettime(CLOCK_REALTIME, &t); tm d; localtime_r(&t.tv_sec, &d);
  if (!tried) {
    const std::string root = android_platform_data_root(); if (root.empty()) return;
    tried = true; const std::string p = root + "/play-log.txt"; struct stat s;
    if (stat(p.c_str(), &s) == 0) { size = long(s.st_size); if (size > 2000000) { rename(p.c_str(), (root + "/play-log-old.txt").c_str()); size = 0; } }
    f = fopen(p.c_str(), "a"); if (f) fprintf(f, "---- game started %04d-%02d-%02d\n", d.tm_year + 1900, d.tm_mon + 1, d.tm_mday);
  }
  if (!f || size > 8000000) return;
  size_t n = strlen(line); while (n && line[n - 1] == '\n') --n;
  size += fprintf(f, "%02d:%02d:%02d.%03ld %.*s\n", d.tm_hour, d.tm_min, d.tm_sec, t.tv_nsec / 1000000, int(n), line); fflush(f);
}
extern "C" int sceClibPrintf(const char* fmt, ...) {
  char line[1024];
  va_list ap; va_start(ap, fmt);
  const int n = vsnprintf(line, sizeof line, fmt, ap);
  va_end(ap);
#ifdef __ANDROID__
  __android_log_write(ANDROID_LOG_INFO, "ChaosLegion", line);
  keep_line(line);
#else
  fputs(line, stderr);
#endif
  return n;
}
extern "C" uint64_t sceKernelGetProcessTimeWide() {
  timespec t{}; clock_gettime(CLOCK_MONOTONIC, &t);
  return uint64_t(t.tv_sec) * 1000000u + uint64_t(t.tv_nsec) / 1000u;
}

extern "C" SceUID sceIoOpen(const char* path, int flags, int) {
  static const char kPrefix[] = "ux0:data/chaos_legion/";
  if (!path || strncmp(path, kPrefix, sizeof kPrefix - 1) != 0 || strstr(path, "..")) return -1;
  int f = (flags & 3) == SCE_O_RDWR ? O_RDWR : (flags & 3) == SCE_O_WRONLY ? O_WRONLY : O_RDONLY;
  if (flags & SCE_O_CREAT) f |= O_CREAT;
  if (flags & SCE_O_TRUNC) f |= O_TRUNC;
  if (flags & SCE_O_APPEND) f |= O_APPEND;
  return open((android_platform_save_root() + "/" + (path + sizeof kPrefix - 1)).c_str(), f | O_CLOEXEC, 0600);
}
int android_file_size(const char* path, SceIoStat* o) { struct stat s; if (!path || stat(path, &s) != 0) return -1; o->st_size = s.st_size; return 0; }
extern "C" int sceIoClose(SceUID fd) { return close(fd); }
extern "C" SceSSize sceIoWrite(SceUID fd, const void* p, SceSize n) { return static_cast<SceSSize>(write(fd, p, n)); }

namespace {
struct Thread { SceKernelThreadEntry entry; SceSize stack; std::string name; pthread_t id; bool started; };
std::mutex g_table;
std::vector<std::unique_ptr<std::recursive_mutex>> g_mutexes;
std::vector<std::unique_ptr<Thread>> g_threads;
void* thread_main(void* p) {
  Thread* t = static_cast<Thread*>(p);
  pthread_setname_np(pthread_self(), t->name.substr(0, 15).c_str());
  t->entry(0, nullptr);
  return nullptr;
}
std::recursive_mutex* mutex_at(SceUID id) {
  std::lock_guard<std::mutex> l(g_table);
  return id >= 0 && size_t(id) < g_mutexes.size() ? g_mutexes[id].get() : nullptr;
}
Thread* thread_at(SceUID id) {
  std::lock_guard<std::mutex> l(g_table);
  return id >= 0 && size_t(id) < g_threads.size() ? g_threads[id].get() : nullptr;
}
}  // namespace
extern "C" SceUID sceKernelCreateMutex(const char*, SceUInt, int, const void*) {
  std::lock_guard<std::mutex> l(g_table);
  g_mutexes.push_back(std::make_unique<std::recursive_mutex>());
  return static_cast<SceUID>(g_mutexes.size() - 1);
}
extern "C" int sceKernelLockMutex(SceUID id, int, SceUInt*) { auto* m = mutex_at(id); if (!m) return -1; m->lock(); return 0; }
extern "C" int sceKernelUnlockMutex(SceUID id, int) { auto* m = mutex_at(id); if (!m) return -1; m->unlock(); return 0; }
extern "C" SceUID sceKernelCreateThread(const char* name, SceKernelThreadEntry e, int, SceSize stack, SceUInt, int, const void*) {
  std::lock_guard<std::mutex> l(g_table);
  g_threads.push_back(std::make_unique<Thread>(Thread{e, stack, name ? name : "game", {}, false}));
  return static_cast<SceUID>(g_threads.size() - 1);
}
extern "C" int sceKernelStartThread(SceUID id, SceSize, void*) {
  Thread* t = thread_at(id);
  if (!t || t->started) return -1;
  pthread_attr_t a; pthread_attr_init(&a);
  pthread_attr_setstacksize(&a, t->stack < 0x80000u ? 0x80000u : t->stack);
  t->started = pthread_create(&t->id, &a, thread_main, t) == 0;
  pthread_attr_destroy(&a);
  return t->started ? 0 : -1;
}
extern "C" int sceKernelWaitThreadEnd(SceUID id, int*, SceUInt*) {
  Thread* t = thread_at(id);
  if (!t || !t->started) return -1;
  pthread_join(t->id, nullptr);
  t->started = false;
  return 0;
}
extern "C" int sceKernelDeleteThread(SceUID) { return 0; }

// --- Sound output (OpenSL ES, available on every supported Android version) ---
namespace {
constexpr int kBuffers = 3;
std::mutex g_sound_m;
std::condition_variable g_sound_cv;
int g_queued = 0, g_frames = 0, g_rate = 44100, g_slot = 0;
bool g_sound_open = false;
std::vector<int16_t> g_pcm[kBuffers];
#ifdef __ANDROID__
SLObjectItf g_engine_obj, g_mix_obj, g_player_obj;
SLPlayItf g_play;
SLAndroidSimpleBufferQueueItf g_queue;
void played(SLAndroidSimpleBufferQueueItf, void*) {
  { std::lock_guard<std::mutex> l(g_sound_m); if (g_queued > 0) --g_queued; }
  g_sound_cv.notify_one();
}
bool open_player() {
  SLEngineItf engine;
  if (slCreateEngine(&g_engine_obj, 0, nullptr, 0, nullptr, nullptr) != SL_RESULT_SUCCESS) return false;
  if ((*g_engine_obj)->Realize(g_engine_obj, SL_BOOLEAN_FALSE) != SL_RESULT_SUCCESS ||
      (*g_engine_obj)->GetInterface(g_engine_obj, SL_IID_ENGINE, &engine) != SL_RESULT_SUCCESS ||
      (*engine)->CreateOutputMix(engine, &g_mix_obj, 0, nullptr, nullptr) != SL_RESULT_SUCCESS ||
      (*g_mix_obj)->Realize(g_mix_obj, SL_BOOLEAN_FALSE) != SL_RESULT_SUCCESS) return false;
  SLDataLocator_AndroidSimpleBufferQueue in{SL_DATALOCATOR_ANDROIDSIMPLEBUFFERQUEUE, kBuffers};
  SLDataFormat_PCM pcm{SL_DATAFORMAT_PCM, 2, static_cast<SLuint32>(g_rate) * 1000, SL_PCMSAMPLEFORMAT_FIXED_16, SL_PCMSAMPLEFORMAT_FIXED_16,
                       SL_SPEAKER_FRONT_LEFT | SL_SPEAKER_FRONT_RIGHT, SL_BYTEORDER_LITTLEENDIAN};
  SLDataSource src{&in, &pcm};
  SLDataLocator_OutputMix mix{SL_DATALOCATOR_OUTPUTMIX, g_mix_obj};
  SLDataSink sink{&mix, nullptr};
  const SLInterfaceID ids[] = {SL_IID_ANDROIDSIMPLEBUFFERQUEUE};
  const SLboolean need[] = {SL_BOOLEAN_TRUE};
  return (*engine)->CreateAudioPlayer(engine, &g_player_obj, &src, &sink, 1, ids, need) == SL_RESULT_SUCCESS &&
         (*g_player_obj)->Realize(g_player_obj, SL_BOOLEAN_FALSE) == SL_RESULT_SUCCESS &&
         (*g_player_obj)->GetInterface(g_player_obj, SL_IID_PLAY, &g_play) == SL_RESULT_SUCCESS &&
         (*g_player_obj)->GetInterface(g_player_obj, SL_IID_ANDROIDSIMPLEBUFFERQUEUE, &g_queue) == SL_RESULT_SUCCESS &&
         (*g_queue)->RegisterCallback(g_queue, played, nullptr) == SL_RESULT_SUCCESS &&
         (*g_play)->SetPlayState(g_play, SL_PLAYSTATE_PLAYING) == SL_RESULT_SUCCESS;
}
void close_player() {
  if (g_player_obj) (*g_player_obj)->Destroy(g_player_obj);
  if (g_mix_obj) (*g_mix_obj)->Destroy(g_mix_obj);
  if (g_engine_obj) (*g_engine_obj)->Destroy(g_engine_obj);
  g_player_obj = g_mix_obj = g_engine_obj = nullptr; g_play = nullptr; g_queue = nullptr;
}
#endif
}  // namespace
void game_sound_pause(bool pause) {
#ifdef __ANDROID__
  std::lock_guard<std::mutex> l(g_sound_m);
  if (g_play) (*g_play)->SetPlayState(g_play, pause ? SL_PLAYSTATE_PAUSED : SL_PLAYSTATE_PLAYING);
#endif
}
extern "C" int sceAudioOutOpenPort(int, int frames, int rate, int) {
  g_frames = frames; g_rate = rate; g_queued = g_slot = 0;
  for (auto& b : g_pcm) b.assign(size_t(frames) * 2, 0);
#ifdef __ANDROID__
  g_sound_open = open_player();
  if (!g_sound_open) { sceClibPrintf("sound output could not be opened"); close_player(); }
#endif
  return 0;  // without a device the mixer still runs, silently and at the right speed
}
extern "C" int sceAudioOutOutput(int, const void* pcm) {
  if (!g_sound_open) { usleep(static_cast<useconds_t>(1000000LL * g_frames / g_rate)); return 0; }
#ifdef __ANDROID__
  std::unique_lock<std::mutex> l(g_sound_m);
  g_sound_cv.wait_for(l, std::chrono::milliseconds(200), [] { return g_queued < kBuffers; });
  if (g_queued >= kBuffers) return 0;  // paused
  memcpy(g_pcm[g_slot].data(), pcm, size_t(g_frames) * 4);
  movie_mix(g_pcm[g_slot].data(), g_frames, g_rate);
  if ((*g_queue)->Enqueue(g_queue, g_pcm[g_slot].data(), static_cast<SLuint32>(g_frames * 4)) == SL_RESULT_SUCCESS) {
    ++g_queued; g_slot = (g_slot + 1) % kBuffers;
  }
#endif
  return 0;
}
extern "C" int sceAudioOutReleasePort(int) {
#ifdef __ANDROID__
  if (g_sound_open) close_player();
#endif
  g_sound_open = false;
  return 0;
}

// Core pinning is the Android scheduler's job.
namespace cl_vita {
void cpu_placement_init() noexcept {}
int cpu_register_current_thread(const char*, ThreadRole, CpuCore) noexcept { return 0; }
int cpu_register_thread_id(int, const char*, ThreadRole, CpuCore) noexcept { return 0; }
bool cpu_pinning_requested() noexcept { return false; }
int cpu_apply_pinning(bool) noexcept { return 0; }
void cpu_placement_log_census() noexcept {}
}  // namespace cl_vita
