// The small part of the PS Vita system interface that the Vita port's renderer,
// texture and audio code uses, provided on Android. Implemented in game/compat.cpp.
#pragma once
#include <malloc.h>
#include <stdint.h>
#include <stdlib.h>
#include <sys/types.h>
#include <unistd.h>

typedef int SceUID;
typedef unsigned int SceSize;
typedef int SceSSize;
typedef unsigned int SceUInt;

extern "C" {
int sceClibPrintf(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
uint64_t sceKernelGetProcessTimeWide(void);  // microseconds

// Files. Only paths under "ux0:data/chaos_legion/" are served, from the private save folder.
enum { SCE_O_RDONLY = 1, SCE_O_WRONLY = 2, SCE_O_RDWR = 3, SCE_O_APPEND = 0x100, SCE_O_CREAT = 0x200, SCE_O_TRUNC = 0x400 };
SceUID sceIoOpen(const char* path, int flags, int mode);
int sceIoClose(SceUID fd);
SceSSize sceIoWrite(SceUID fd, const void* p, SceSize n);

// Threads and locks.
enum { SCE_KERNEL_CPU_MASK_USER_1 = 2 };
typedef int (*SceKernelThreadEntry)(SceSize args, void* argp);
SceUID sceKernelCreateMutex(const char* name, SceUInt attr, int count, const void* opt);
int sceKernelLockMutex(SceUID id, int count, SceUInt* timeout);
int sceKernelUnlockMutex(SceUID id, int count);
SceUID sceKernelCreateThread(const char* name, SceKernelThreadEntry entry, int prio, SceSize stack, SceUInt attr, int cpu, const void* opt);
int sceKernelStartThread(SceUID id, SceSize args, void* argp);
int sceKernelWaitThreadEnd(SceUID id, int* status, SceUInt* timeout);
int sceKernelDeleteThread(SceUID id);

// Sound output: one stereo 16-bit port; Output blocks until there is room.
enum { SCE_AUDIO_OUT_PORT_TYPE_BGM = 1, SCE_AUDIO_OUT_MODE_STEREO = 1 };
int sceAudioOutOpenPort(int type, int frames, int rate, int mode);
int sceAudioOutOutput(int port, const void* pcm);
int sceAudioOutReleasePort(int port);
}

// Memory queries: Android manages memory itself, so these only keep the telemetry compiling.
struct SceKernelFreeMemorySizeInfo { int size, size_user, size_cdram, size_phycont; };
inline int sceKernelGetFreeMemorySize(SceKernelFreeMemorySizeInfo* i) { i->size_user = i->size_cdram = i->size_phycont = 0; return 0; }
enum { SCE_KERNEL_MEMBLOCK_TYPE_USER_RW = 0 };
inline SceUID sceKernelAllocMemBlock(const char*, int, SceSize, void*) { return -1; }  // the caller then uses calloc
inline int sceKernelGetMemBlockBase(SceUID, void**) { return -1; }
inline int sceKernelFreeMemBlock(SceUID) { return -1; }
typedef void* SceClibMspace;
struct SceClibMspaceStats { size_t capacity, peak_in_use, current_in_use; };
inline SceClibMspace sceClibMspaceCreate(void*, SceSize) { return nullptr; }
inline void* sceClibMspaceCalloc(SceClibMspace, size_t, size_t) { return nullptr; }
inline void sceClibMspaceFree(SceClibMspace, void*) {}
inline void sceClibMspaceMallocStatsFast(SceClibMspace, SceClibMspaceStats*) {}
inline int scePowerGetArmClockFrequency() { return 0; }
inline int scePowerGetBusClockFrequency() { return 0; }
inline int scePowerGetGpuClockFrequency() { return 0; }
inline int scePowerGetGpuXbarClockFrequency() { return 0; }
inline int sceGxmEndScene(void*, void*, void*) { return 0; }
inline int sceGxmFinish(void*) { return 0; }
// The Vita button combination for the speed display is not used on Android.
struct SceCtrlData { uint32_t buttons; uint8_t lx, ly, rx, ry; };
enum { SCE_CTRL_START = 8, SCE_CTRL_LTRIGGER = 0x100, SCE_CTRL_RTRIGGER = 0x200 };
inline int sceCtrlPeekBufferPositive(int, SceCtrlData*, int) { return 0; }

// Only the video code asks for these; its own sound thread is not used on Android.
typedef int SceAudioOutMode; typedef int SceAudioOutChannelFlag; typedef int SceGxmMemoryAttribFlags;
enum { SCE_AUDIO_OUT_PORT_TYPE_MAIN = 0, SCE_AUDIO_OUT_MODE_MONO = 0, SCE_AUDIO_VOLUME_0DB = 32768, SCE_AUDIO_VOLUME_FLAG_L_CH = 1, SCE_AUDIO_VOLUME_FLAG_R_CH = 2,
  SCE_GXM_MEMORY_ATTRIB_READ = 1, SCE_GXM_MEMORY_ATTRIB_WRITE = 2, SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_PHYCONT_NC_RW = 1 };
inline int sceAudioOutSetVolume(int, SceAudioOutChannelFlag, int*) { return 0; }
inline int sceGxmMapMemory(void*, SceSize, SceGxmMemoryAttribFlags) { return -1; }
inline int sceGxmUnmapMemory(void*) { return 0; }
struct SceKernelLwMutexWork { int unused; };
inline int sceKernelCreateLwMutex(SceKernelLwMutexWork*, const char*, SceUInt, int, const void*) { return -1; }
inline int sceKernelLockLwMutex(SceKernelLwMutexWork*, int, SceUInt*) { return 0; }
inline int sceKernelUnlockLwMutex(SceKernelLwMutexWork*, int) { return 0; }
inline int sceKernelDelayThread(SceUInt us) { usleep(us); return 0; }
inline int sceKernelExitDeleteThread(int r) { return r; }
struct SceIoStat { long long st_size; };
int android_file_size(const char* path, SceIoStat* s);
inline int sceIoGetstat(const char* path, SceIoStat* s) { return android_file_size(path, s); }
