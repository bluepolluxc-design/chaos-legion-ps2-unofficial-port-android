// The game's window: one EGL context on the game thread, surfaces that come and go with the activity.
#include <EGL/egl.h>
#include <android/native_window_jni.h>
#include <jni.h>
#include <pthread.h>
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <vector>
#include "android_platform.h"
#include "game.h"
#ifdef LEGION_TESTING
#include "watch.h"
#endif
#include "playlog.h"
#include "vitaGL.h"

namespace cl_decomp { extern float g_android_view_x, g_android_hud_side; }
namespace {
std::mutex g_m;
std::condition_variable g_cv;
ANativeWindow* g_window = nullptr;  // what the activity offers
ANativeWindow* g_used = nullptr;    // what the game thread draws to
bool g_quit = false, g_running = false;
std::atomic<int> g_frames{0};  // pictures shown so far
EGLDisplay g_dpy = EGL_NO_DISPLAY;
EGLContext g_ctx = EGL_NO_CONTEXT;
EGLSurface g_surf = EGL_NO_SURFACE;
EGLConfig g_cfg;
std::atomic<int> g_height{0};       // lines the game draws, 0 = as many as the screen has
std::atomic<int> g_shape{0};        // 0 whole screen, 1 16:9, 2 4:3 as on the PS2
double g_aspect = 16 / 9.0;         // width of the picture for each unit of height; fixed once the game runs
std::atomic<bool> g_half{false};    // 30 FPS

void drop_surface() {
  eglMakeCurrent(g_dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
  if (g_surf != EGL_NO_SURFACE) eglDestroySurface(g_dpy, g_surf);
  g_surf = EGL_NO_SURFACE;
}
// Waits for a window and draws to it. False when the game should end. Call with the lock held.
// The shoulder buttons of TouchPad reach 0.18 of the screen's height in from the sides. While they are shown, the life bar
// and the map stand next to them instead of under them; with a controller they go to the edges.
std::atomic<bool> g_touch{true};
double g_beside = 0;  // free space beside the picture, in screen heights
void place_hud() {
  const double room = g_aspect - 4 / 3.0;  // how far the parts can be from their place in the 4:3 picture, both sides together
  const double in = g_touch ? std::max(0.0, 0.15 - g_beside) : 0;
  cl_decomp::g_android_hud_side = room > 0.01 ? float(std::max(0.0, 1 - 2 * in / room)) : 0.0f;
}

bool attach(std::unique_lock<std::mutex>& l) {
  for (;;) {
    if (g_surf != EGL_NO_SURFACE && g_used == g_window && !g_quit) return true;
    drop_surface();
    g_used = nullptr;
    g_cv.notify_all();
    g_cv.wait(l, [] { return g_window || g_quit; });
    if (g_quit) return false;
    // Fewer lines: the phone's own display hardware stretches the smaller picture to the full screen.
    EGLint format = 0; eglGetConfigAttrib(g_dpy, g_cfg, EGL_NATIVE_VISUAL_ID, &format);
    ANativeWindow_setBuffersGeometry(g_window, 0, 0, format);
    const int full_w = ANativeWindow_getWidth(g_window), full_h = ANativeWindow_getHeight(g_window), want_h = g_height;
    if (want_h > 0 && full_h > want_h) ANativeWindow_setBuffersGeometry(g_window, (full_w * want_h / full_h) & ~1, want_h, format);
    g_surf = eglCreateWindowSurface(g_dpy, g_cfg, g_window, nullptr);
    if (g_surf == EGL_NO_SURFACE || !eglMakeCurrent(g_dpy, g_surf, g_surf, g_ctx)) {
      sceClibPrintf("window surface failed: 0x%x", eglGetError());
      g_quit = true;
      continue;
    }
    eglSwapInterval(g_dpy, 1);
    g_used = g_window;
    EGLint dw = 0, dh = 0; eglQuerySurface(g_dpy, g_surf, EGL_WIDTH, &dw); eglQuerySurface(g_dpy, g_surf, EGL_HEIGHT, &dh);
    static bool fixed = false;
    if (!fixed && full_h > 0) {
      fixed = true;
      g_aspect = g_shape == 2 ? 4 / 3.0 : g_shape == 1 ? 16 / 9.0 : std::max(4 / 3.0, double(full_w) / full_h);
      cl_decomp::g_android_view_x = float(4 / 3.0 / g_aspect);
      g_beside = std::max(0.0, (double(full_w) / full_h - g_aspect) / 2);
      place_hud();
    }
    sceClibPrintf("picture %dx%d on a %dx%d screen, %d pictures a second, shape %.3f", dw, dh, full_w, full_h, g_half ? 30 : 60, g_aspect);
  }
}
bool open_gl() {
  g_dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
  if (!eglInitialize(g_dpy, nullptr, nullptr)) return false;
  const EGLint want[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_RED_SIZE, 8,
                         EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_DEPTH_SIZE, 24, EGL_NONE};
  EGLint n = 0;
  if (!eglChooseConfig(g_dpy, want, &g_cfg, 1, &n) || n < 1) return false;
  const EGLint ver[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
  g_ctx = eglCreateContext(g_dpy, g_cfg, EGL_NO_CONTEXT, ver);
  return g_ctx != EGL_NO_CONTEXT;
}
JavaVM* g_vm;
jobject g_activity;
void* game_thread(void*) {
  pthread_setname_np(pthread_self(), "game");
  bool ok = open_gl();
  if (!ok) sceClibPrintf("OpenGL ES 3 could not be started: 0x%x", eglGetError());
  if (ok) { std::unique_lock<std::mutex> l(g_m); ok = attach(l); }
  if (ok) game_run();
  { std::lock_guard<std::mutex> l(g_m); drop_surface(); g_used = nullptr; g_running = false; }
  g_cv.notify_all();
  JNIEnv* env;
  if (g_vm->AttachCurrentThread(&env, nullptr) == JNI_OK) {
    env->CallVoidMethod(g_activity, env->GetMethodID(env->GetObjectClass(g_activity), "ended", "()V"));
    g_vm->DetachCurrentThread();
  }
  return nullptr;
}
}  // namespace

// The picture is centred; what it does not cover stays black.
static int g_view[4];
bool g_skip_draws = false;
bool game_half_rate() { return g_half; }
void game_window_begin() {
  if (g_skip_draws) return;
  EGLint w = 0, h = 0;
  eglQuerySurface(g_dpy, g_surf, EGL_WIDTH, &w);
  eglQuerySurface(g_dpy, g_surf, EGL_HEIGHT, &h);
  glDisable(GL_SCISSOR_TEST);
  glClearColor(0, 0, 0, 1);
  glClear(GL_COLOR_BUFFER_BIT);
  const int vw = std::min(w, int(h * g_aspect + .5)), vh = std::min(h, int(w / g_aspect + .5));
  g_view[0] = (w - vw) / 2; g_view[1] = (h - vh) / 2; g_view[2] = vw; g_view[3] = vh;
  glViewport((w - vw) / 2, (h - vh) / 2, vw, vh);
  glScissor((w - vw) / 2, (h - vh) / 2, vw, vh);
  glEnable(GL_SCISSOR_TEST);
}
// The PC version puts a picture file behind the pause menu that the PS2 disc doesn't have. Here it is the moment the game was
// paused, darkened: START was pressed, so the finished picture is kept before the game gets to know about it.
bool android_platform_start_seen();
static std::vector<uint8_t> g_shot;
static int g_shot_w, g_shot_h;
static bool g_shot_new, g_pause_shown;
static void keep_shot() {
  const int w = 512, h = std::max(2, (512 * g_view[3] / g_view[2] + 1) & ~1);
  GLint draw = 0, read = 0, tex = 0, unit = 0, pack = 0;
  glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw); glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read);
  glGetIntegerv(GL_RENDERBUFFER_BINDING, &tex); glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &pack); (void)unit;
  const GLboolean scissor = glIsEnabled(GL_SCISSOR_TEST);
  GLuint fb = 0, rb = 0;
  glGenFramebuffers(1, &fb); glGenRenderbuffers(1, &rb);
  glBindRenderbuffer(GL_RENDERBUFFER, rb); glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, w, h);
  glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fb); glFramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rb);
  glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
  glDisable(GL_SCISSOR_TEST);
  glBlitFramebuffer(g_view[0], g_view[1], g_view[0] + g_view[2], g_view[1] + g_view[3], 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_LINEAR);
  glBindFramebuffer(GL_READ_FRAMEBUFFER, fb); glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
  std::vector<uint8_t> px(size_t(w) * h * 4);
  glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
  glBindFramebuffer(GL_DRAW_FRAMEBUFFER, draw); glBindFramebuffer(GL_READ_FRAMEBUFFER, read);
  glBindRenderbuffer(GL_RENDERBUFFER, tex); glBindBuffer(GL_PIXEL_PACK_BUFFER, pack);
  glDeleteFramebuffers(1, &fb); glDeleteRenderbuffers(1, &rb);
  if (scissor) glEnable(GL_SCISSOR_TEST);
  if (const GLenum e = glGetError()) { sceClibPrintf("pause picture failed: 0x%x", e); return; }
  g_shot.resize(px.size());
  for (int y = 0; y < h; ++y) for (int x = 0; x < w * 4; ++x)  // top line first, 40 % as bright
    g_shot[size_t(y) * w * 4 + x] = (x & 3) == 3 ? 255 : uint8_t(px[size_t(h - 1 - y) * w * 4 + x] * 2 / 5);
  g_shot_w = w; g_shot_h = h; g_shot_new = true;
}
namespace cl_decomp {
void cl_plat_draw_movie_rgba(uint32_t w, uint32_t h, const uint8_t* rgba, int32_t movie_clip_id, uint32_t frame_num, bool new_frame);
bool g_android_pause_picture() {
  g_pause_shown = true;
  if (g_shot.empty()) return false;
  cl_plat_draw_movie_rgba(g_shot_w, g_shot_h, g_shot.data(), 0x7e, 0, g_shot_new);
  g_shot_new = false;
  return true;
}
}

void game_window_swap() {
  if (g_skip_draws) { g_skip_draws = false; std::unique_lock<std::mutex> l(g_m); if (g_used != g_window) attach(l); return; }
  g_skip_draws = g_half;
#ifdef LEGION_TESTING
  watch_frame();
#endif
  static bool start_before = false;
  const bool start = android_platform_start_seen();
  if (start && !start_before && !g_pause_shown && g_surf != EGL_NO_SURFACE && g_view[2] > 0) keep_shot();
  start_before = start; g_pause_shown = false;
  if (g_surf != EGL_NO_SURFACE && g_view[2] > 0) playlog_frame(g_view[0], g_view[1], g_view[2], g_view[3]);
  if (g_surf != EGL_NO_SURFACE && eglSwapBuffers(g_dpy, g_surf)) ++g_frames;
  std::unique_lock<std::mutex> l(g_m);
  if (g_used != g_window) attach(l);
}
unsigned game_gl_error() { const GLenum e = glGetError(); while (glGetError() != GL_NO_ERROR) {} return e; }
bool game_quit_requested() { std::lock_guard<std::mutex> l(g_m); return g_quit; }
void game_request_quit() { { std::lock_guard<std::mutex> l(g_m); g_quit = true; } g_cv.notify_all(); }

#define GAME(ret, name) extern "C" JNIEXPORT ret JNICALL Java_dev_chaosport_legion_GameActivity_##name
GAME(void, start)(JNIEnv* env, jobject self, jstring data, jstring save) {
  if (g_running) return;
  const char* d = env->GetStringUTFChars(data, nullptr);
  const char* s = env->GetStringUTFChars(save, nullptr);
  if (d && s) android_platform_set_roots(d, s);
  if (d) env->ReleaseStringUTFChars(data, d);
  if (s) env->ReleaseStringUTFChars(save, s);
  env->GetJavaVM(&g_vm);
  g_activity = env->NewGlobalRef(self);
  g_running = true;
  pthread_attr_t a; pthread_attr_init(&a); pthread_attr_setstacksize(&a, 8u << 20); pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
  pthread_t t;
  if (pthread_create(&t, &a, game_thread, nullptr) != 0) g_running = false;
  pthread_attr_destroy(&a);
}
// surface: null when the window is going away; returns once the game thread has let go of it.
GAME(void, window)(JNIEnv* env, jclass, jobject surface) {
  ANativeWindow* next = surface ? ANativeWindow_fromSurface(env, surface) : nullptr;
  std::unique_lock<std::mutex> l(g_m);
  ANativeWindow* old = g_window;
  g_window = next;
  g_cv.notify_all();
  g_cv.wait(l, [&] { return !old || g_used != old || old == next || !g_running; });
  if (old) ANativeWindow_release(old);
}
GAME(void, video)(JNIEnv*, jclass, jint height, jint fps, jint shape) { g_height = height; g_half = fps == 30; g_shape = shape; }
GAME(void, touchButtons)(JNIEnv*, jclass, jboolean on) { g_touch = on; place_hud(); }
GAME(void, sound)(JNIEnv*, jclass, jboolean on) { game_sound_pause(!on); }
GAME(jint, frames)(JNIEnv*, jclass) { return g_frames; }
GAME(void, quit)(JNIEnv*, jclass) { game_request_quit(); }
GAME(void, pad)(JNIEnv*, jclass, jint buttons, jint lx, jint ly, jint rx, jint ry) {
  android_platform_set_pad(static_cast<uint16_t>(buttons), lx, ly, rx, ry);
}
