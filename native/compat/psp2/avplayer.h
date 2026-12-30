// Stand-in for the Vita's video player, on top of video/movie_player.h.
#pragma once
#include "vita_compat.h"
#include "video/movie_player.h"
typedef int SceAvPlayerHandle;
enum { SCE_TRUE = 1, SCE_FALSE = 0 };
struct SceAvPlayerFrameInfo { uint8_t* pData; struct { struct { uint32_t width, height; } video; struct { uint32_t sampleRate, size; uint16_t channelCount; } audio; } details; };
struct SceAvPlayerInitData {
  struct { void* objectPointer; void* (*allocate)(void*, uint32_t, uint32_t); void (*deallocate)(void*, void*); void* (*allocateTexture)(void*, uint32_t, uint32_t); void (*deallocateTexture)(void*, void*); } memoryReplacement;
  struct { void* objectPointer; void (*eventCallback)(void*, int32_t, int32_t, void*); } eventReplacement;
  int debugLevel; uint32_t basePriority; int numOutputVideoFrameBuffers; int autoStart;
};
extern bool g_movie_silent, g_movie_loop;  // set just before AddSource (cl_movie.cpp)
inline SceAvPlayerHandle sceAvPlayerInit(SceAvPlayerInitData*) { return 1; }
inline int sceAvPlayerAddSource(SceAvPlayerHandle, const char* p) { return movie_open(p, g_movie_loop, g_movie_silent) ? 0 : -1; }
inline int sceAvPlayerSetLooping(SceAvPlayerHandle, int) { return 0; }
inline int sceAvPlayerIsActive(SceAvPlayerHandle) { return movie_active(); }
inline bool sceAvPlayerGetVideoData(SceAvPlayerHandle, SceAvPlayerFrameInfo* i) { int w = 0, h = 0; i->pData = const_cast<uint8_t*>(movie_picture(&w, &h)); i->details.video.width = uint32_t(w); i->details.video.height = uint32_t(h); return i->pData != nullptr; }
inline bool sceAvPlayerGetAudioData(SceAvPlayerHandle, SceAvPlayerFrameInfo*) { return false; }  // the player mixes its own sound
inline uint64_t sceAvPlayerCurrentTime(SceAvPlayerHandle) { return movie_time_ms(); }
inline int sceAvPlayerStop(SceAvPlayerHandle) { return 0; }
inline int sceAvPlayerClose(SceAvPlayerHandle) { movie_close(); return 0; }
