// Always on: writes down when the picture is black and what the game was doing, and how a fight goes.
// All log lines are also kept in play-log.txt next to the game files (compat.cpp), so a run by hand can be read later.
#include "playlog.h"
#include <GLES3/gl3.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/processmgr.h>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include "cl_globals.h"

int g_draw_calls;
namespace {
using namespace cl_decomp;
constexpr int kW = 64, kH = 36, kRing = 4;
const uint8_t* menu(uint32_t va) { return reinterpret_cast<const uint8_t*>(cl_globals::g_MenuSlotData) + (va - 0x00ad2a38u); }
template <class T> T get(const void* p, size_t o = 0) { T v; memcpy(&v, static_cast<const uint8_t*>(p) + o, sizeof v); return v; }

struct Now { uint64_t us = 0; float pos[3] = {}, yaw = 0; int hp = 0, soul = 0, draws = 0; uint32_t fade = 0, flags = 0; uint16_t task[3] = {}, fight = 0; uint8_t fades[4] = {}, scene = 0, region = 0; bool pad = false; };
Now g_ring[kRing], g_start; bool g_used[kRing];
GLuint g_tex, g_fbo, g_pbo[kRing]; unsigned g_frame; int g_lit_before = -1; bool g_black;
int g_hp = -1; uint16_t g_fight = 0xffff; uint64_t g_last_state;

void say(const char* f, ...) __attribute__((format(printf, 1, 2)));
void say(const char* f, ...) {
  char b[400]; va_list a; va_start(a, f); vsnprintf(b, sizeof b, f, a); va_end(a);
  sceClibPrintf("play %s", b);
}
Now capture() {
  Now n; const uint8_t* me = reinterpret_cast<const uint8_t*>(cl_globals::g_Player0Buf);
  n.us = sceKernelGetProcessTimeWide(); memcpy(n.pos, me + 0x750, sizeof n.pos);
  n.hp = get<int16_t>(me, 0x1e0c); n.region = me[0x1e24]; n.soul = get<int16_t>(cl_globals::g_MissionConfigWork, 0x14);
  n.yaw = get<float>(menu(0x00ad2e88u)); n.fade = get<uint32_t>(menu(0x00ad61a8u)); n.fight = get<uint16_t>(menu(0x00ad2e18u));
  n.scene = *menu(0x00ad6384u); n.pad = *menu(0x00ad63eau) == 1; n.draws = g_draw_calls;
  n.fades[0] = cl_globals::g_ScreenFadeActive; n.fades[1] = cl_globals::g_FadeReqType; n.fades[2] = cl_globals::g_FadeOverlayBusy_00694d82; n.fades[3] = cl_globals::g_LoadNowLoadingFlag;
  if (cl_globals::g_CurrentTaskPtr) memcpy(n.task, reinterpret_cast<const uint8_t*>(cl_globals::g_CurrentTaskPtr) + 8, sizeof n.task);
  return n;
}
void state(const char* what, const Now& n) {
  say("%s | task=%u,%u,%u fight=%u scene=%u buttons=%d loading=%u | fade=%08x screenfade=%u,%u,%u | pos=%.0f,%.0f,%.0f region=%u yaw=%.2f hp=%d soul=%d | draws=%d", what, n.task[0], n.task[1], n.task[2], n.fight, n.scene, n.pad,
    n.fades[3], n.fade, n.fades[0], n.fades[1], n.fades[2], n.pos[0], n.pos[1], n.pos[2], n.region, n.yaw, n.hp, n.soul, n.draws);
}
void judge(const uint8_t* px, const Now& n) {  // share of the picture that is not black, in thousandths
  int lit = 0; for (int i = 0; i < kW * kH; ++i) lit += px[i * 4] > 20 || px[i * 4 + 1] > 20 || px[i * 4 + 2] > 20;
  lit = lit * 1000 / (kW * kH);
  if (!g_black && lit < 50) {  // the life and soul display alone stays below this
    g_black = true; g_start = n; char w[64]; snprintf(w, sizeof w, "BLACK begins, lit %d -> %d of 1000", g_lit_before, lit); state(w, n);
  } else if (g_black && lit >= 70) {
    g_black = false; char w[64]; snprintf(w, sizeof w, "BLACK ends after %.2f s", static_cast<double>(n.us - g_start.us) / 1e6); state(w, n);
  }
  g_lit_before = lit;
}
}  // namespace

void playlog_note(const char* text) { say("%s", text); }
void playlog_frame(int x, int y, int w, int h) {
  const Now n = capture(); g_draw_calls = 0;
  const unsigned slot = g_frame++ % kRing;
  if (n.fight != g_fight) { char t[48]; snprintf(t, sizeof t, "fight state %d -> %u", g_fight == 0xffff ? -1 : int(g_fight), n.fight); g_fight = n.fight; state(t, n); }
  if (n.hp != g_hp) { if (g_hp > 0 && n.hp < g_hp) say("hit: life %d -> %d at %.0f,%.0f,%.0f region=%u", g_hp, n.hp, n.pos[0], n.pos[1], n.pos[2], n.region); if (n.hp <= 0 && g_hp > 0) state("life ran out", n); g_hp = n.hp; }
  if (n.us - g_last_state > 10000000) { g_last_state = n.us; if (n.pad) state("now", n); }

  GLint draw = 0, read = 0, pbo = 0, tex = 0;
  glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw); glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read); glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &pbo);
  if (!g_fbo) {
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &tex);
    glGenTextures(1, &g_tex); glBindTexture(GL_TEXTURE_2D, g_tex); glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, kW, kH); glBindTexture(GL_TEXTURE_2D, GLuint(tex));
    glGenFramebuffers(1, &g_fbo); glBindFramebuffer(GL_DRAW_FRAMEBUFFER, g_fbo); glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g_tex, 0);
    glGenBuffers(kRing, g_pbo); for (GLuint b : g_pbo) { glBindBuffer(GL_PIXEL_PACK_BUFFER, b); glBufferData(GL_PIXEL_PACK_BUFFER, kW * kH * 4, nullptr, GL_STREAM_READ); }
  }
  glBindBuffer(GL_PIXEL_PACK_BUFFER, g_pbo[slot]);
  if (g_used[slot]) {  // the picture of kRing frames ago; the graphics chip is done with it, so nothing waits
    if (const void* p = glMapBufferRange(GL_PIXEL_PACK_BUFFER, 0, kW * kH * 4, GL_MAP_READ_BIT)) judge(static_cast<const uint8_t*>(p), g_ring[slot]);
    glUnmapBuffer(GL_PIXEL_PACK_BUFFER);
  }
  const GLboolean sc = glIsEnabled(GL_SCISSOR_TEST); glDisable(GL_SCISSOR_TEST);
  glBindFramebuffer(GL_READ_FRAMEBUFFER, 0); glBindFramebuffer(GL_DRAW_FRAMEBUFFER, g_fbo);
  glBlitFramebuffer(x, y, x + w, y + h, 0, 0, kW, kH, GL_COLOR_BUFFER_BIT, GL_NEAREST);
  glBindFramebuffer(GL_READ_FRAMEBUFFER, g_fbo); glReadPixels(0, 0, kW, kH, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
  g_ring[slot] = n; g_used[slot] = true;
  glBindBuffer(GL_PIXEL_PACK_BUFFER, GLuint(pbo)); glBindFramebuffer(GL_READ_FRAMEBUFFER, GLuint(read)); glBindFramebuffer(GL_DRAW_FRAMEBUFFER, GLuint(draw));
  if (sc) glEnable(GL_SCISSOR_TEST);
}
