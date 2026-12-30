// Starts and paces the game. Follows the Vita port's main() and platform file (MIT, (c) 2026 dtwnkhung).
#include "game.h"
#ifdef LEGION_TESTING
#include "autopilot.h"
#endif
#include <time.h>
#include <cstring>
#include <exception>
#include "android_platform.h"
#include "audio/dsound_vita.h"
#include "cl_globals.h"
#include "cl_platform.h"
#include "cl_trainer.h"
#include "cl_types.h"
#include "cl_vita_gfx_defaults.h"
#include "d3d8_shim.h"
#include "vita_compat.h"
#include "vita_pad_map.h"
#include "ps2/convert.h"

namespace cl_decomp {
extern "C" void CL_THISCALL MT_MAIN_FRAMEWORK_ResetFlags(void* self);
extern "C" int32_t CL_STDCALL CL_WinMain(void* hInstance, void* hPrevInstance, char* lpCmdLine, int32_t nCmdShow);
extern "C" void CL_CDECL CL_Sound_InitSystem(void);
extern "C" void CL_CDECL CL_Movie_InitSystem(void);
extern "C" void CL_CDECL CL_Title_StopMovie(void);
extern "C" void CL_CDECL CL_Player_EnsureActorDescs(void);
extern "C" void CL_CDECL CL_Enemy_EnsureActorDescs(void);

bool cl_plat_poll_events() { return !game_quit_requested(); }
void cl_plat_wait_vblank() {
  // Swapping already waits for the display; this only holds back displays faster than 60 Hz.
  static uint64_t last = 0;
  const uint64_t now = sceKernelGetProcessTimeWide();
  if (game_half_rate()) {  // a drawn step may take longer than a skipped one, so hold to a steady beat of 60 steps
    static uint64_t due = 0;
    due += 16667;
    if (now > due + 50000 || due > now + 50000) due = now;
    if (due > now) { const timespec t{0, static_cast<long>((due - now) * 1000)}; nanosleep(&t, nullptr); }
  } else
  if (last && now - last < 15800) {
    const uint64_t us = 16667 - (now - last);
    const timespec t{0, static_cast<long>(us * 1000)};
    nanosleep(&t, nullptr);
  }
  last = sceKernelGetProcessTimeWide();
  static uint32_t frames = 0; static uint64_t since = last;
  if (++frames % 300 == 0) {  // a line every five seconds, to follow test runs
    uint16_t s[3] = {};
    if (cl_globals::g_CurrentTaskPtr) memcpy(s, reinterpret_cast<const uint8_t*>(cl_globals::g_CurrentTaskPtr) + 8, sizeof s);
    sceClibPrintf("status frame=%u fps=%.1f task=%u,%u,%u gl=0x%x", frames, 300e6 / static_cast<double>(last - since), s[0], s[1], s[2], game_gl_error());
    since = last;
  }
}
void cl_plat_trainer_open() { cl_trainer_open_from_menu(); }
bool cl_plat_diag_enabled() { return true; }
void cl_plat_diag_log(const char* fmt, ...) {
  char s[512];
  va_list ap; va_start(ap, fmt);
  vsnprintf(s, sizeof s, fmt, ap);
  va_end(ap);
  sceClibPrintf("[diag] %s", s);
}
void cl_plat_flush_logs() {}
void cl_plat_pad_poll(int32_t port, int32_t slot, uint8_t* out) {
  if (!out || port != 0) return;
  AndroidPad p = android_platform_get_pad();
#ifdef LEGION_TESTING
  if (slot == 0) { autopilot_step(&p.buttons, &p.lx, &p.ly); }
#endif
  VitaPadInput in{};
  in.menu_mode = cl_globals::g_InputActivePort == 0;
  in.lx = in.ly = in.rx = in.ry = 0x80;
  bool capture = cl_trainer_state().menu_open || cl_trainer_state().suppress_game_pad;
  if (slot == 0) {
    capture = cl_trainer_step_input(p.buttons, true, cl_trainer_state().frame_counter);
    cl_trainer_apply_frame();
  }
  if (!capture) {
    in.buttons = p.buttons;  // same bit order as the Vita's extended pad
    in.is_ext2 = true;
    in.lx = p.lx; in.ly = p.ly; in.rx = p.rx; in.ry = p.ry;
    in.button_preset = cl_globals::g_UdConfPresetIndex;
    in.pad_bindings = cl_globals::g_KeyBindingTableB;
    in.key_config_editing = cl_globals::g_KeyCfgEditing_006754ad != 0U;
  }
  vita_build_cl_pad_packet(in, out);
}
}  // namespace cl_decomp

void game_run() {
  using namespace cl_decomp;
  sceClibPrintf("game start");
  try {
    if (const int n = ps2::add_effect_pictures(android_platform_data_root())) sceClibPrintf("made %d effect pictures", n);
  } catch (const std::exception& e) { sceClibPrintf("effect pictures: %s", e.what()); }
  cl_vita::audio_init(44100);
  CL_Sound_InitSystem();
  CL_Movie_InitSystem();
  cl_trainer_reset_default();
  CL_Player_EnsureActorDescs();
  CL_Enemy_EnsureActorDescs();
  void* fw = cl_globals::g_MainFrameworkBuf;
  MT_MAIN_FRAMEWORK_ResetFlags(fw);
  cl_globals::g_MainFrameworkBuf[0x2a5a5] = 1;  // window has focus
  cl_globals::g_SubFrameworkMgr = reinterpret_cast<uintptr_t>(fw);
  char none[] = "";
  const int32_t r = CL_WinMain(nullptr, nullptr, none, 1);
  sceClibPrintf("game ended: %d", static_cast<int>(r));
  CL_Title_StopMovie();
  cl_vita::audio_shutdown();
  cl_vita_d3d_shutdown();
}
