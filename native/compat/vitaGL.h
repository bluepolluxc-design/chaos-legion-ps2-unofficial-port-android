// The renderer's OpenGL calls are plain OpenGL ES, so they go straight to the system driver.
#pragma once
#include <GLES3/gl3.h>
#include "vita_compat.h"
typedef double GLdouble;
#define glClearDepth(z) glClearDepthf(static_cast<GLfloat>(z))
enum { VGL_MEM_VRAM, VGL_MEM_RAM, VGL_MEM_PHYCONT };
// "Plenty free": the static mesh cache is limited by its entry count instead.
inline size_t vglMemFree(int) { return size_t(512) << 20; }
inline size_t vglMemTotal(int) { return size_t(512) << 20; }
// Called by the renderer (game/window.cpp).
void game_window_begin();  // sets viewport for a new frame
void game_window_swap();   // shows the frame; waits while the app is in the background
extern int g_draw_calls;
extern bool g_skip_draws;  // 30 FPS: the game still runs 60 steps a second, but every other picture is not drawn
#ifdef LEGION_TESTING  // native/game/watch.cpp: looks at the picture after each draw when asked to
extern int g_watch_draws;
void watch_draw(unsigned mode, int count);
#define CL_WATCH(m, c) (g_watch_draws ? watch_draw(m, int(c)) : (void)0)
#else
#define CL_WATCH(m, c) (void)0
#endif
#define glDrawArrays(m, s, c) (g_skip_draws ? (void)0 : (++g_draw_calls, glDrawArrays(m, s, c), CL_WATCH(m, c)))
#define glDrawElements(m, c, t, i) (g_skip_draws ? (void)0 : (++g_draw_calls, glDrawElements(m, c, t, i), CL_WATCH(m, c)))
#define glClear(b) (g_skip_draws ? (void)0 : glClear(b))
