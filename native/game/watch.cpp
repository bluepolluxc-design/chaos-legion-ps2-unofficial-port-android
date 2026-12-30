// Test help, only on while the test player runs: finds which draw makes a large white patch.
#include "watch.h"
#include <GLES3/gl31.h>
#include <psp2/kernel/clib.h>
#include <cstdint>
#include <cstring>
#include "renderer/d3d8_vita.h"

int g_watch_draws;
namespace {
constexpr int kW = 120, kH = 54;
bool g_on; GLuint g_fbo, g_tex; int g_frame, g_reports, g_last = -10000, g_draw, g_white;
// Share of pure white in the picture so far, in thousandths.
int white() {
  GLint draw = 0, read = 0, vp[4], tex = 0;
  glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw); glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read);
  glGetIntegerv(GL_VIEWPORT, vp);
  if (!g_fbo) {
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &tex);
    glGenTextures(1, &g_tex); glBindTexture(GL_TEXTURE_2D, g_tex); glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, kW, kH);
    glBindTexture(GL_TEXTURE_2D, GLuint(tex));
    glGenFramebuffers(1, &g_fbo); glBindFramebuffer(GL_DRAW_FRAMEBUFFER, g_fbo);
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g_tex, 0);
  }
  const GLboolean sc = glIsEnabled(GL_SCISSOR_TEST);
  glDisable(GL_SCISSOR_TEST);
  glBindFramebuffer(GL_READ_FRAMEBUFFER, GLuint(draw)); glBindFramebuffer(GL_DRAW_FRAMEBUFFER, g_fbo);
  glBlitFramebuffer(vp[0], vp[1], vp[0] + vp[2], vp[1] + vp[3], 0, 0, kW, kH, GL_COLOR_BUFFER_BIT, GL_NEAREST);
  static uint8_t px[kW * kH * 4];
  GLint pbo = 0; glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &pbo); if (pbo) glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
  glBindFramebuffer(GL_READ_FRAMEBUFFER, g_fbo); glReadPixels(0, 0, kW, kH, GL_RGBA, GL_UNSIGNED_BYTE, px);
  if (pbo) glBindBuffer(GL_PIXEL_PACK_BUFFER, GLuint(pbo));
  glBindFramebuffer(GL_READ_FRAMEBUFFER, GLuint(read)); glBindFramebuffer(GL_DRAW_FRAMEBUFFER, GLuint(draw));
  if (sc) glEnable(GL_SCISSOR_TEST);
  int n = 0;
  for (int i = 0; i < kW * kH; ++i) n += px[i * 4] > 250 && px[i * 4 + 1] > 250 && px[i * 4 + 2] > 250;
  return n * 1000 / (kW * kH);
}
}  // namespace

void watch_set(bool on) { g_on = on; }
void watch_draw(unsigned mode, int count) {
  ++g_draw;
  const int now = white();
  if (now >= g_white + 12) {
    GLint tex = 0, w = 0, h = 0, bl[3] = {}, buf = 0, prog = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &tex);
    if (tex) { glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &w); glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &h); }
    glGetIntegerv(GL_BLEND_SRC_RGB, &bl[0]); glGetIntegerv(GL_BLEND_DST_RGB, &bl[1]); bl[2] = glIsEnabled(GL_BLEND);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &buf); glGetIntegerv(GL_CURRENT_PROGRAM, &prog);
    sceClibPrintf("white draw %d: %d -> %d of 1000, mode=%u count=%d tex=%d %dx%d blend=%d %x/%x vbo=%d prog=%d", g_draw, g_white, now, mode, count, tex, w, h, bl[2], bl[0], bl[1], buf, prog);
    void* p = nullptr; glGetVertexAttribPointerv(0, GL_VERTEX_ATTRIB_ARRAY_POINTER, &p);
    if (!buf && p) for (int i = 0; i < 4 && i < count; ++i) {
      cl_vita::CLVertex v; std::memcpy(&v, static_cast<const uint8_t*>(p) + i * sizeof v, sizeof v);
      sceClibPrintf("white   v%d %.2f %.2f %.2f col=%08x uv=%.3f,%.3f", i, v.x, v.y, v.z, v.diffuse_abgr, v.u, v.v);
    }
  }
  g_white = now;
}
void watch_frame() {
  if (!g_on) return;
  ++g_frame;
  if (g_watch_draws) { g_watch_draws = 0; sceClibPrintf("white frame %d end: %d draws, %d of 1000", g_frame, g_draw, g_white); return; }
  if (g_frame % 15 || g_reports >= 25 || g_frame - g_last < 240) return;
  const int n = white();
  if (n < 25) return;
  g_last = g_frame; ++g_reports; g_watch_draws = 1; g_draw = 0; g_white = 0;
  sceClibPrintf("white frame %d: %d of 1000, checking the next frame", g_frame, n);
}
