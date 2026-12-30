#include "autopilot.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <vector>
#include "cl_globals.h"
#include "cl_trainer.h"
#include "cl_types.h"
#include "vita_compat.h"
#include "../video/movie_player.h"

namespace cl_decomp {
extern uint32_t g_android_intermission_tick;
extern "C" uint64_t CL_CDECL CL_Stage_EvalFloorIfWalkable(float* floor_out, const float* pos);
extern "C" int32_t CL_CDECL CL_Stage_CheckWall(float* out, const float* from, const float* to, const float* wall);
extern "C" uint32_t CL_CDECL CL_Save_IsSlotValidAndChecksumOk(uint32_t slot);
extern "C" void CL_Gcs_GetDebugInfo(uint32_t* pc, uint32_t* wait, int32_t* timer);
}
using namespace cl_decomp;
namespace {
std::atomic<int> g_mode{0};
constexpr int kN = 128, kCell = 16;
constexpr uint16_t kCross = 0x4000;
uint8_t* menu(uint32_t va) { return reinterpret_cast<uint8_t*>(cl_globals::g_MenuSlotData) + (va - 0x00ad2a38u); }
uint8_t* player() { return reinterpret_cast<uint8_t*>(cl_globals::g_Player0Buf); }
uint8_t* mission() { return reinterpret_cast<uint8_t*>(cl_globals::g_MissionConfigWork); }
template <class T> T get(const void* p, size_t o = 0) { T v; memcpy(&v, static_cast<const uint8_t*>(p) + o, sizeof v); return v; }
// The game keeps its button settings with the two bytes swapped against the pad's own order.
uint16_t button(int i) { const uint16_t b = get<uint16_t>(cl_globals::g_GameConfig, size_t(i) * 2); return uint16_t(b << 8 | b >> 8); }

struct Cell { float h = 0; uint8_t region = 0; bool floor = false; };
struct State {
  uint32_t frame = 0, idle = 0;
  bool played = false, legion = false;
  Cell cell[kN * kN];
  std::vector<uint8_t> visited = std::vector<uint8_t>(kN * kN), blocked = std::vector<uint8_t>(kN * kN * 4);
  std::vector<int> path;
  uint32_t planned = 0;
  const char* goal = "";
  float turn = 3.14159265f, last[2] = {}, from[2] = {}, want = 0;
  int stuck = 0, moving = 0, wrong = 0;
  int foes = -1, foe_life = 0; uint32_t progress = 0, away_until = 0; float away = 0;
  float still[2] = {}; uint32_t still_since = 0; int still_life = 0; uint32_t box = 0;
  uint32_t fight_until = 0, script = 0; int nests = 0, items = 0;
  const uint8_t* boss = nullptr; int boss_life = -1;
} s;

int index_of(float x, float z) {
  const int cx = int(x + 1024) / kCell, cz = int(z + 1024) / kCell;
  return cx < 0 || cz < 0 || cx >= kN || cz >= kN ? -1 : cz * kN + cx;
}
void centre(int i, float* p) { p[0] = float(i % kN * kCell + 8 - 1024); p[1] = s.cell[i].h; p[2] = float(i / kN * kCell + 8 - 1024); p[3] = 1; }
bool armed(int r) {  // same tests as CL_Gcs_TickRegionTriggers
  if (r < 1 || r > 15) return false;
  const uint8_t* e = menu(0x00ad6228u) + r * 8;
  if (get<uint16_t>(e, 6) == 0) return false;
  if (e[1] && ((e[0] & 2) != 0) != (*menu(0x00ad63aeu + e[1]) != 0)) return false;
  return e[2] == 0 || *menu(0x00ad62a8u + uint32_t(r)) < e[2];
}
void survey() {
  for (int i = 0; i < kN * kN; ++i) {
    Cell& c = s.cell[i]; c = Cell{};
    float p[4], f[4] = {}; centre(i, p);
    const uint64_t r = CL_Stage_EvalFloorIfWalkable(f, p);
    if (!r) continue;
    const uint8_t* tri = cl_ptr32_decode<uint8_t>(uint32_t(r));
    if (!tri || tri == reinterpret_cast<const uint8_t*>(cl_globals::g_StageTileClear)) continue;
    c.floor = std::isfinite(f[3]); c.h = f[3];
    c.region = tri[(r >> 32) & 2 ? 6 : 4];
  }
}
// The list is garbage while a stage loads; -1 then. The player is always in a good one.
int alive(std::vector<const uint8_t*>* out) {
  uint32_t h = get<uint32_t>(menu(0x00ad6160u)); int n = 0; bool me = false;
  for (int guard = 0; h && guard < 512; ++guard) {
    const uint8_t* a = cl_ptr32_decode<uint8_t>(h);
    if (reinterpret_cast<uintptr_t>(a) < 0x100000 || (reinterpret_cast<uintptr_t>(a) & 3)) return -1;
    me |= a == player();
    if ((a[0x1d0] == 1 || a[0x1d0] == 3) && a[0x20] != player()[0x20] && get<int16_t>(a, 0x1e0c) > 0 && !(a[0x22] & 0x40)) { ++n; if (out) out->push_back(a); }
    h = get<uint32_t>(a, 0x0c);
  }
  return me ? n : -1;
}
// Things on the floor that move the stage's script on when they are taken, such as the keys of gates.
void keys(std::vector<const float*>* out) {
  uint32_t h = get<uint32_t>(menu(0x00ad6194u));
  for (int guard = 0; h && guard < 64; ++guard) {
    const uint8_t* a = cl_ptr32_decode<uint8_t>(h);
    if (reinterpret_cast<uintptr_t>(a) < 0x100000 || (reinterpret_cast<uintptr_t>(a) & 3)) return;
    if (get<int16_t>(a, 0x8ec) != 0 && get<uint16_t>(a, 0x8ee) != 0) out->push_back(reinterpret_cast<const float*>(a + 0x40));
    h = get<uint32_t>(a, 0x0c);
  }
}
bool nest(const uint8_t* a) { return a[0x1d0] == 3; }  // enemies keep coming out of these until they are destroyed
void plan(const std::vector<const uint8_t*>& all, const std::vector<const float*>& items) {
  std::vector<const uint8_t*> foes; for (const uint8_t* a : all) if (nest(a)) foes.push_back(a);
  const bool nests = !foes.empty() && s.frame >= s.fight_until; if (!nests) foes = all;
  static const int dx[4] = {1, -1, 0, 0}, dz[4] = {0, 0, 1, -1};
  s.path.clear(); s.planned = s.frame; s.goal = "nowhere";
  const uint8_t* me = player(); const float* pos = reinterpret_cast<const float*>(me + 0x750);
  survey();
  const int start = index_of(pos[0], pos[2]); if (start < 0) return;
  s.cell[start].floor = true;
  float wall[8] = {}; if (const uint8_t* d = cl_ptr32_decode<uint8_t>(get<uint32_t>(me, 0x1dc8))) memcpy(wall, d + 0x90, sizeof wall);
  std::vector<uint8_t> foe(kN * kN);
  for (const uint8_t* a : foes) { const int i = index_of(get<float>(a, 0x750), get<float>(a, 0x758)); if (i >= 0) for (int z = -1; z <= 1; ++z) for (int x = -1; x <= 1; ++x) { const int j = i + z * kN + x; if (j >= 0 && j < kN * kN && std::fabs(s.cell[j].h - get<float>(a, 0x754)) < 40) foe[j] = 1; } }
  std::vector<uint8_t> key(kN * kN); for (const float* p : items) { const int i = index_of(p[0], p[2]); if (i >= 0) key[i] = 1; }
  std::vector<int> prev(kN * kN, -1), q{start}; prev[start] = start;
  int to_foe = -1, to_region = -1, to_new = -1, to_key = -1;
  for (size_t k = 0; k < q.size() && to_foe < 0; ++k) {
    const int i = q[k];
    if (foe[i]) { to_foe = i; break; }
    if (to_key < 0 && key[i]) to_key = i;
    if (to_region < 0 && armed(s.cell[i].region)) to_region = i;
    if (!s.visited[i]) to_new = i;  // the farthest one wins
    for (int d = 0; d < 4; ++d) {
      const int x = i % kN + dx[d], z = i / kN + dz[d]; if (x < 0 || z < 0 || x >= kN || z >= kN) continue;
      const int j = z * kN + x;
      if (prev[j] >= 0 || !s.cell[j].floor || s.blocked[size_t(i) * 4 + d]) continue;
      if (i != start && std::fabs(s.cell[j].h - s.cell[i].h) > 14) continue;
      float a[4], b[4], o[4]; if (i == start) memcpy(a, pos, sizeof a); else centre(i, a);
      centre(j, b);
      if (CL_Stage_CheckWall(o, a, b, wall) != 0 && std::hypot(o[0] - b[0], o[2] - b[2]) > 6) continue;
      prev[j] = i; q.push_back(j);
    }
  }
  int t = to_foe >= 0 ? (s.goal = nests ? "nest" : "enemy", to_foe) : to_key >= 0 ? (s.goal = "item", to_key) : to_region >= 0 ? (s.goal = "trigger", to_region) : to_new >= 0 ? (s.goal = "explore", to_new) : -1;
  if (nests && to_foe < 0) s.fight_until = s.frame + 600;  // no way there now: fight what is near for a while
  if (t < 0) { std::fill(s.visited.begin(), s.visited.end(), 0); std::fill(s.blocked.begin(), s.blocked.end(), 0); return; }
  for (; t != start; t = prev[t]) s.path.push_back(t);  // the next step is at the back
}
// The menu between stages: save once in an empty file (never over an existing one), then go to the next stage.
struct { uint32_t tick = 0, seen = 0; bool saved = false; int state = -1; } inter;
uint16_t intermission() {
  constexpr uint16_t kUp = 0x10, kDown = 0x40, kCircle = 0x2000;
  const uint8_t* ctx = reinterpret_cast<uint8_t*>(cl_globals::g_MsgWinWork);
  const uint16_t root = cl_globals::g_Unk00677616, root_cur = uint16_t(cl_globals::g_McMenuCursor_00677618);
  const uint16_t save = cl_globals::g_McSaveCheckState, slot = uint16_t(cl_globals::g_McSlotCursor_00677658);
  const int now = ctx[0x18] == 13 ? 1000 + root * 100 + (root == 4 ? save : 0) : ctx[0x18];
  if (now != inter.state) { inter.state = now; sceClibPrintf("autopilot intermission menu=%u step=%u cursor=%u saveroot=%u save=%u file=%u", ctx[0x18], ctx[0x19], ctx[0x4c], root, save, slot + 1); }
  if (ctx[0x18] == 13 && root == 4 && root_cur == 0 && save == 7) inter.saved = true;  // "saved" is showing
  if (s.frame % 40 >= 5) return 0;  // one short press at a time
  switch (ctx[0x18]) {
    case 1: {
      if (ctx[0x19] == 0x11) return kCircle;  // "really go to the title / quit?": no
      if (ctx[0x19] != 1) return 0;
      const int save_at = (ctx[0] & 1) ? 2 : 3, next_at = (ctx[0] & 1) ? 7 : 8, want = inter.saved ? next_at : save_at;
      return ctx[0x4c] == want ? kCross : ctx[0x4c] < want ? kDown : kUp;
    }
    case 12: return kCross;  // the stage that is offered
    case 13:
      if (root == 2) return inter.saved ? kCircle : root_cur == 0 ? kCross : kUp;
      if (root != 4) return 0;
      if (root_cur != 0) return kCircle;  // the load list: leave it
      if (save == 5) return kCircle;       // "overwrite?": no
      if (save == 7 || save == 8) return kCross;
      if (save != 4) return 0;
      if (inter.saved) return kCircle;
      for (uint32_t i = 0; i < 6; ++i) if (CL_Save_IsSlotValidAndChecksumOk(i) == 0) return slot == i ? kCross : slot < i ? kDown : kUp;
      inter.saved = true; sceClibPrintf("autopilot does not save: every file is in use"); return 0;
    default: return kCircle;  // any other page: back out
  }
}
}  // namespace

static bool g_no_saves = false;  // a test that starts in the middle must not fill the save files
void autopilot_no_saves() { g_no_saves = true; }
bool autopilot_is_test() { return g_no_saves; }
void autopilot_played() { s.played = true; }
void autopilot_set_mode(int mode) { g_mode = mode; }
std::atomic<int> g_hands{0};
int autopilot_state() { return g_mode <= 0 ? 0 : g_hands > 0 ? 2 : 1; }

void autopilot_step(uint16_t* buttons, uint8_t* lx, uint8_t* ly) {
  const int mode = g_mode; if (mode <= 0) return;
  // Someone plays along: keep the hands off until nothing was touched for 30 seconds. Life still refills.
  if (*buttons != 0 || std::abs(int(*lx) - 128) > 24 || std::abs(int(*ly) - 128) > 24) {
    if (g_hands <= 0) sceClibPrintf("autopilot pauses, someone is playing");
    g_hands = 1800;
  }
  if (g_hands > 0) {
    if (--g_hands == 0) sceClibPrintf("autopilot plays on");
    CLTrainerState& t = cl_trainer_state(); t.enabled = t.freeze_health = mode >= 2; t.freeze_soul = t.one_hit_kill = mode >= 3;
    s.path.clear(); s.moving = 0; s.still_since = s.progress = s.frame; return;
  }
  ++s.frame;
  CLTrainerState& cheat = cl_trainer_state();
  cheat.enabled = mode >= 2; cheat.freeze_health = mode >= 2; cheat.freeze_soul = cheat.one_hit_kill = mode >= 3;
  // A test that starts late has a new hero with 200 life, whom a late boss kills with one hit before
  // the refill can help. Give the most life the game allows; these runs are never saved.
  if (mode >= 2 && g_no_saves && mission()[0x0e] < 2) {
    const int16_t most = 1000; uint8_t* life = mission() + 0x5a + mission()[0x0e] * 0x18;
    if (get<int16_t>(life) > 0 && get<int16_t>(life) < most) { memcpy(life, &most, sizeof most); sceClibPrintf("autopilot test hero has %d life now", most); }
  }
  const uint8_t* me = player();
  const float* pos = reinterpret_cast<const float*>(me + 0x750);
  const int16_t hp = get<int16_t>(me, 0x1e0c);
  bool control = cl_globals::g_InputActivePort != 0 && cl_globals::g_StageSlotPtr != 0 && hp > 0 && *menu(0x00ad63eau) == 1 && *menu(0x00ad6384u) == 0 && get<uint32_t>(menu(0x00ad6160u)) != 0;
  std::vector<const uint8_t*> foes; if (control && alive(&foes) < 0) { control = false; foes.clear(); }
  if (s.frame % 300 == 0) {
    uint32_t pc = 0, wait = 0; int32_t timer = 0; if (get<uint32_t>(menu(0x00ad61c4u))) CL_Gcs_GetDebugInfo(&pc, &wait, &timer);
    sceClibPrintf("autopilot control=%d pos=%.0f,%.0f,%.0f hp=%d foes=%d goal=%s path=%d region=%u sp=%d legion=%u script=0x%x inp=%u evt=%u", control, pos[0], pos[1], pos[2], hp, int(foes.size()), s.goal, int(s.path.size()),
      me[0x1e24], get<int16_t>(mission(), 0x14), *menu(0x00ad2e91u), pc, *menu(0x00ad63eau), *menu(0x00ad6384u));
  }
  if (cl_globals::g_HudMsgBannerState_00673b60[1] == 1) {  // a tutorial box waits for a button
    if (s.box == 0) sceClibPrintf("autopilot closes a tutorial box");
    if (++s.box % 40 >= 30 && s.box > 60) *buttons |= kCross;
    s.still_since = s.progress = s.frame; s.path.clear(); s.moving = 0; return;
  }
  s.box = 0;
  static int16_t last_hp = 0;  // say what killed the hero
  if (hp <= 0 && last_hp > 0) sceClibPrintf("autopilot hero died at %.0f,%.0f,%.0f, had %d life, last hit value %d", pos[0], pos[1], pos[2], last_hp, get<int16_t>(me, 0x1a4));
  else if (hp > 0 && hp + 40 < last_hp) sceClibPrintf("autopilot hero hit for %d, %d left", last_hp - hp, hp);
  last_hp = hp;
  if (!control) {  // scenes, results and questions: confirm now and then, once a stage has been played
    s.path.clear();
    if (g_android_intermission_tick != inter.tick) {
      if (inter.seen == 0) { inter.saved = g_no_saves; inter.state = -1; }
      inter.tick = g_android_intermission_tick; inter.seen = 60; s.idle = 0;
      *buttons |= intermission(); return;
    }
    if (inter.seen > 0) --inter.seen;
    if (movie_active()) { s.idle = 0; return; }  // let videos play to their end
    if (s.played && ++s.idle > 240 && s.idle % 120 < 6) *buttons |= kCross;
    return;
  }
  if (!s.played) { s.played = true; sceClibPrintf("autopilot takes over, buttons attack=%x jump=%x legion=%x", button(0), button(2), button(4)); }
  s.idle = 0;
  if (std::hypot(pos[0] - s.last[0], pos[2] - s.last[1]) > 100) { std::fill(s.visited.begin(), s.visited.end(), 0); std::fill(s.blocked.begin(), s.blocked.end(), 0); s.path.clear(); s.moving = 0; }  // moved to another place
  s.last[0] = pos[0]; s.last[1] = pos[2];
  if ((*menu(0x00ad2e91u) != 0) != s.legion) { s.legion = !s.legion; sceClibPrintf("autopilot legion %s", s.legion ? "summoned" : "gone"); }
  const int here = index_of(pos[0], pos[2]);
  if (here >= 0) for (int z = -3; z <= 3; ++z) for (int x = -3; x <= 3; ++x) { const int j = here + z * kN + x; if (j >= 0 && j < kN * kN) s.visited[j] = 1; }

  std::vector<const float*> items; keys(&items);
  const int nests = int(std::count_if(foes.begin(), foes.end(), nest));
  if (nests != s.nests || int(items.size()) != s.items) {
    s.nests = nests; s.items = int(items.size()); s.path.clear();
    sceClibPrintf("autopilot sees %d nests and %d items that matter, script=0x%x", nests, s.items, s.script);
    for (const float* p : items) sceClibPrintf("autopilot item at %.0f,%.0f,%.0f", p[0], p[1], p[2]);
    for (const uint8_t* a : foes) if (nest(a)) sceClibPrintf("autopilot nest at %.0f,%.0f,%.0f life %d", get<float>(a, 0x750), get<float>(a, 0x754), get<float>(a, 0x758), get<int16_t>(a, 0x1e0c));
  }
  if (get<uint32_t>(menu(0x00ad61c4u))) {  // the script went on: a closed way may be open now
    uint32_t pc = 0, wait = 0; int32_t timer = 0; CL_Gcs_GetDebugInfo(&pc, &wait, &timer);
    if (pc != s.script) { s.script = pc; std::fill(s.blocked.begin(), s.blocked.end(), 0); std::fill(s.visited.begin(), s.visited.end(), 0); }
  }
  const bool hunt = nests > 0 && s.frame >= s.fight_until;
  const uint8_t* near = nullptr; float best = 1e9f;
  for (const uint8_t* a : foes) { if (hunt && !nest(a)) continue; const float d = std::hypot(get<float>(a, 0x750) - pos[0], get<float>(a, 0x758) - pos[2]); if (d < best) { best = d; near = a; } }
  // The boss comes first whenever it can be reached; its helpers never end.
  const uint8_t* boss = nullptr;
  for (const uint8_t* a : foes) if (a[0x1d0] == 1 && get<uint16_t>(a, 0x1ce) < 0x20) boss = a;
  if (boss != s.boss) { s.boss = boss; s.boss_life = -1; }
  if (boss) {
    const float d = std::hypot(get<float>(boss, 0x750) - pos[0], get<float>(boss, 0x758) - pos[2]);
    const int16_t bl = get<int16_t>(boss, 0x1e0c);
    if (bl != s.boss_life || s.frame % 300 == 0) sceClibPrintf("autopilot boss %02x life %d at %.0f,%.0f,%.0f, %.0f away, state=%u.%u.%u/%u flags=%02x,%02x hurt=%u/%u", get<uint16_t>(boss, 0x1ce), bl,
      get<float>(boss, 0x750), get<float>(boss, 0x754), get<float>(boss, 0x758), d, boss[0x1d8], boss[0x1d9], boss[0x1da], boss[0x1df9], boss[0x22], boss[0x1f], boss[0x188], boss[0x194]);
    s.boss_life = bl;
    if (!hunt && d < 80 && s.frame >= s.away_until) { near = boss; best = d; }
  }
  // Enemies near but none hurt for a while: something is in the way, so walk off in another direction for two seconds.
  int life = 0; for (const uint8_t* a : foes) life += get<int16_t>(a, 0x1e0c);
  if (int(foes.size()) != s.foes) { sceClibPrintf("autopilot enemies %d -> %d", s.foes, int(foes.size())); s.foes = int(foes.size()); s.progress = s.frame; }
  if (life != s.foe_life || !near || best >= 26) { s.foe_life = life; s.progress = s.frame; }
  if (s.frame - s.progress > 480) { s.away += 2.4f; s.away_until = s.frame + 120; s.progress = s.frame; s.path.clear(); sceClibPrintf("autopilot walks away, nothing hit for 8 s at %.0f,%.0f", pos[0], pos[2]); }
  // On one spot with no enemy hurt for 5 seconds, whatever the reason: jump off in another direction.
  if (std::hypot(pos[0] - s.still[0], pos[2] - s.still[1]) > 12 || life != s.still_life || s.frame < s.away_until) { s.still[0] = pos[0]; s.still[1] = pos[2]; s.still_life = life; s.still_since = s.frame; }
  if (s.frame - s.still_since > 300) {
    s.still_since = s.frame; s.away += 2.4f; s.away_until = s.frame + 90; s.path.clear(); *buttons |= button(2);
    sceClibPrintf("autopilot stood still for 5 s at %.0f,%.0f,%.0f, nearest enemy %.0f away, height %.0f", pos[0], pos[1], pos[2], best, near ? get<float>(near, 0x754) : 0.f);
  }
  float tx = 0, tz = 0; bool go = false;
  if (s.frame < s.away_until) {
    tx = pos[0] + 100 * std::sin(s.away); tz = pos[2] + 100 * std::cos(s.away); go = true;
    if (s.frame % 45 < 5) *buttons |= button(2);
  } else if (near && best < 26) {
    tx = get<float>(near, 0x750); tz = get<float>(near, 0x758); go = best > 8;
    if (near == boss && get<float>(boss, 0x754) < pos[1] - 12 && s.frame % 50 < 5) *buttons |= button(2);  // it floats: jump at it
    if (s.frame % 16 < 4) *buttons |= button(0);
    if (!s.legion && get<int16_t>(mission(), 0x14) > 0 && s.frame % 600 >= 300 && s.frame % 600 < 306) *buttons |= button(4);
  } else if (boss && near == boss && s.frame % 1200 < 900) {  // straight at it, the way round after that
    tx = get<float>(boss, 0x750); tz = get<float>(boss, 0x758); go = true;
    if (s.frame % 60 < 4) *buttons |= button(2);
  } else {
    if (s.path.empty() || s.frame - s.planned > 120) plan(foes, items);
    if (hunt && s.frame % 90 < 4) *buttons |= button(0);  // cut a way through
    while (s.path.size() > 1) { float p[4]; centre(s.path.back(), p); if (std::hypot(p[0] - pos[0], p[2] - pos[2]) > 14) break; s.path.pop_back(); }
    if (!s.path.empty()) {
      float p[4]; centre(s.path.back(), p); tx = p[0]; tz = p[2]; go = true;
      if (s.path.size() == 1 && std::hypot(tx - pos[0], tz - pos[2]) < 5) { s.path.clear(); go = false; }
    }
    for (const float* p : items) if (std::hypot(p[0] - pos[0], p[2] - pos[2]) < 24 && std::fabs(p[1] - pos[1]) < 40 && foes.empty()) { tx = p[0]; tz = p[2]; go = true; }
    if (!go && near && best < 60) {  // already in the enemy's cell but out of the sword's reach: go straight at it
      tx = get<float>(near, 0x750); tz = get<float>(near, 0x758); go = true;
    }
  }
  if (!go) { s.moving = 0; return; }
  const float yaw = std::atan2(tx - pos[0], tz - pos[2]);
  // Learn once which way the stick turns the walk: compare the way asked for with the way taken.
  if (s.moving == 0) { s.from[0] = pos[0]; s.from[1] = pos[2]; s.want = yaw; }
  if (++s.moving == 40) {
    const float mx = pos[0] - s.from[0], mz = pos[2] - s.from[1], len = std::hypot(mx, mz);
    if (len > 8 && std::cos(std::atan2(mx, mz) - s.want) < -.6f && ++s.wrong >= 3) { s.wrong = 0; s.turn = s.turn == 0 ? 3.14159265f : 0; sceClibPrintf("autopilot turned its stick round"); }
    else if (len > 8 && std::cos(std::atan2(mx, mz) - s.want) > 0) s.wrong = 0;
    if (len < 5) {
      if (!s.path.empty() && here >= 0) {
        const int j = s.path.back(), d = j == here + 1 ? 0 : j == here - 1 ? 1 : j == here + kN ? 2 : j == here - kN ? 3 : -1;
        if (d >= 0 && ++s.stuck > 1) s.blocked[size_t(here) * 4 + d] = 1;
      }
      s.path.clear(); *buttons |= button(2);
    } else s.stuck = 0;
    s.moving = 0;
  }
  const float a = yaw + s.turn - get<float>(menu(0x00ad2e88u));
  *lx = uint8_t(std::lround(128 + 127 * std::sin(a))); *ly = uint8_t(std::lround(128 - 127 * std::cos(a)));
}
