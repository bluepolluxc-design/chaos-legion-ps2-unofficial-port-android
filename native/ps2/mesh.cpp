// PS2 (VIF packet) meshes -> the PC game's prebuilt-buffer .CPC mesh block, the
// layout CL_Cpc_RelocatePointersAlt walks.
#include "convert.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <stdexcept>
#include <unordered_map>
namespace ps2 {
namespace {
constexpr uint32_t kBboxSize = 0xd0;
constexpr uint32_t kFvfRigid = 0x10112;    // xyz, normal, one 3-float uv
constexpr uint32_t kFvfSkinned = 0x11116;  // xyz + packed palette index, normal, uv

[[noreturn]] void fail(const std::string& m) { throw std::runtime_error(m); }
struct View {
  const uint8_t* p; size_t n;
  uint32_t u32(size_t o) const { if (o + 4 > n) fail("read past the end"); uint32_t v; memcpy(&v, p + o, 4); return v; }
  float f32(size_t o) const { uint32_t u = u32(o); float f; memcpy(&f, &u, 4); return f; }
};
void put(Bytes& b, const void* p, size_t n) { auto* c = static_cast<const uint8_t*>(p); b.insert(b.end(), c, c + n); }
void set32(Bytes& b, size_t o, uint32_t v) { memcpy(&b[o], &v, 4); }
void setf(Bytes& b, size_t o, float v) { memcpy(&b[o], &v, 4); }
void align(Bytes& b, size_t a) { while (b.size() % a) b.push_back(0); }

struct Vert { float pos[3]; uint32_t bone; float nrm[3]; float uv[3]; };
struct VertHash { size_t operator()(const std::array<uint32_t, 10>& a) const { size_t h = 1469598103934665603ull; for (auto v : a) h = (h ^ v) * 1099511628211ull; return h; } };
struct Prim { std::vector<Vert> v; std::vector<uint16_t> idx; std::unordered_map<std::array<uint32_t, 10>, uint16_t, VertHash> seen; };
struct Builder {
  std::vector<Prim> prims{1};
  float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
  uint16_t add(const Vert& v) {
    Prim& p = prims.back();
    std::array<uint32_t, 10> k; memcpy(k.data(), &v, 40);
    auto it = p.seen.find(k); if (it != p.seen.end()) return it->second;
    const auto i = static_cast<uint16_t>(p.v.size()); p.v.push_back(v); p.seen.emplace(k, i);
    for (int a = 0; a < 3; ++a) { lo[a] = std::min(lo[a], v.pos[a]); hi[a] = std::max(hi[a], v.pos[a]); }
    return i;
  }
  void tri(Vert a, Vert b, Vert c) {
    if (prims.back().v.size() > 65530) prims.emplace_back();
    // PS2 strips carry no reliable winding; follow the vertex normals.
    float e1[3], e2[3], d = 0;
    for (int i = 0; i < 3; ++i) { e1[i] = b.pos[i] - a.pos[i]; e2[i] = c.pos[i] - a.pos[i]; }
    const float n[3] = {e1[1]*e2[2]-e1[2]*e2[1], e1[2]*e2[0]-e1[0]*e2[2], e1[0]*e2[1]-e1[1]*e2[0]};
    for (int i = 0; i < 3; ++i) d += n[i] * (a.nrm[i] + b.nrm[i] + c.nrm[i]);
    if (d < 0) std::swap(b, c);
    auto& p = prims.back();
    const uint16_t i0 = add(a), i1 = add(b), i2 = add(c);
    if (i0 == i1 || i1 == i2 || i0 == i2) return;
    p.idx.push_back(i0); p.idx.push_back(i1); p.idx.push_back(i2);
  }
};
struct Piece { uint32_t bone[2]; float off[2][3]; };

// Reads one piece: bounding box, then packets, until end. Counts bytes it cannot place.
void read_piece(const View& f, size_t at, size_t end, const Piece& pc, bool skinned, Builder& out, MeshStats& st) {
  if (at + kBboxSize > end) fail("mesh piece is too short");
  size_t o = at + kBboxSize; ++st.pieces;
  // Packet list: header size in the low 24 bits, then one offset|flags word per packet group.
  const uint32_t list = f.u32(o) & 0xffffff; if (list < 16 || list % 16 || o + list > end) fail("bad packet list");
  o += list;
  while (o + 16 <= end) {
    const uint32_t cyc = f.u32(o + 8), unp = f.u32(o + 12);
    if (cyc != 0x01000404u || ((unp >> 24) & 0x6fu) != 0x6cu) {
      // Known glue: chain tags (..70), program starts (..15), padding.
      const uint32_t w0 = f.u32(o), hi8 = w0 >> 24;
      const bool rest0 = f.u32(o + 4) == 0 && cyc == 0 && unp == 0;
      if (!(rest0 && (hi8 == 0x70 || hi8 == 0x15 || hi8 == 0x60 || hi8 == 0x17 || hi8 == 0x11 || w0 == 0))) st.unread_bytes += 16;
      o += 16; continue;
    }
    // One GIF packet, possibly split over several UNPACKs.
    Bytes buf; size_t need = 16;
    o += 12;
    for (;;) {
      const uint32_t code = f.u32(o);
      uint32_t n = (code >> 16) & 0xff; if (n == 0) n = 256;
      o += 4;
      if (o + n * 16u > end) fail("packet runs past its piece");
      put(buf, f.p + o, n * 16u); o += n * 16u;
      const View b{buf.data(), buf.size()};
      const uint32_t nloop = b.u32(0) & 0x7fff, nreg = b.u32(4) >> 28;
      need = 16u + 16u * nloop * nreg;
      if (buf.size() >= need) break;
      size_t next = o; bool found = false;
      for (; next < o + 16 && next + 4 <= end; next += 4) if (((f.u32(next) >> 24) & 0x6f) == 0x6c) { found = true; break; }
      if (!found) fail("split packet has no continuation");
      o = next;
    }
    o = (o + 15) & ~size_t(15);
    const View b{buf.data(), buf.size()};
    const uint32_t nloop = b.u32(0) & 0x7fff, nreg = b.u32(4) >> 28, regs = b.u32(8);
    if (nreg == 1 && (regs & 0xf) == 0xe) continue;  // GS state; the PC material replaces it
    if (nreg != 3 || regs != 0x412) { st.unread_bytes += buf.size(); continue; }
    ++st.strips;
    Vert v[3];
    for (uint32_t i = 0; i < nloop; ++i) {
      const size_t q = 16 + i * 48u;
      Vert w{}; for (int a = 0; a < 3; ++a) { w.nrm[a] = b.f32(q + 16 + a * 4); w.pos[a] = b.f32(q + 32 + a * 4); }
      w.uv[0] = b.f32(q); w.uv[1] = b.f32(q + 4); w.uv[2] = 0;
      const uint32_t mi = b.u32(q + 44);
      if (mi > 1) fail("vertex uses matrix " + std::to_string(mi));
      for (int a = 0; a < 3; ++a) { w.pos[a] += pc.off[mi][a]; if (!std::isfinite(w.pos[a])) fail("bad vertex position"); }
      w.bone = skinned ? pc.bone[mi] + 1 : 0;
      v[0] = v[1]; v[1] = v[2]; v[2] = w;
      if (i >= 2 && (b.u32(q + 28) & 0x8000) == 0) { out.tri(v[0], v[1], v[2]); }
    }
  }
}

std::vector<size_t> piece_table(const View& f, size_t at, size_t end) {
  std::vector<size_t> t; const uint32_t first = f.u32(at);
  if (first < 16 || first % 16 || at + first > end) fail("not a mesh block");
  for (uint32_t o = 0; o < first; o += 4) {
    const uint32_t v = f.u32(at + o); if (v == 0) break;
    if (at + v > end || (!t.empty() && at + v <= t.back())) fail("bad mesh piece table");
    t.push_back(at + v);
  }
  return t;
}

struct Bone { uint8_t has_mesh, parent, link; float bind[3]; };

Bytes write_cpc(Builder& bl, const std::vector<Bone>& bones, MeshStats& st) {
  const bool skinned = !bones.empty();
  const uint32_t nodes = skinned ? static_cast<uint32_t>(bones.size()) : 1;
  Bytes o(0x58, 0);
  const size_t node_at = o.size(); o.resize(o.size() + nodes * 0xe8u);
  for (uint32_t i = 0; i < nodes; ++i) {
    const size_t n = node_at + i * 0xe8u; snprintf(reinterpret_cast<char*>(&o[n]), 0x80, "node%u", i);
    set32(o, n + 0x90, 0xffffffffu);  // no parent: the game writes every node's world matrix itself
  }
  const size_t obj = o.size(); o.resize(o.size() + 0x180);
  const size_t mat = o.size(); o.resize(o.size() + 0x2a4);
  const size_t tex = o.size(); o.resize(o.size() + 0x194);
  set32(o, 0x00, static_cast<uint32_t>(node_at)); set32(o, 0x04, nodes);
  set32(o, 0x28, static_cast<uint32_t>(obj)); set32(o, 0x2c, 1);
  set32(o, 0x30, static_cast<uint32_t>(mat)); set32(o, 0x34, 1);
  set32(o, 0x38, static_cast<uint32_t>(tex)); set32(o, 0x3c, 1);

  memcpy(&o[obj], "mesh", 4);
  set32(o, obj + 0x12c, 1);  // one mesh template
  set32(o, obj + 0x154, skinned ? nodes : 0);
  for (int a = 0; a < 3; ++a) { setf(o, obj + 0x160 + a * 4u, bl.lo[a]); setf(o, obj + 0x16c + a * 4u, bl.hi[a]); }

  memcpy(&o[mat], "mat", 3);
  set32(o, mat + 0x88, 1);  // two sided, as on PS2
  for (uint32_t c : {0x8cu, 0x90u, 0x94u, 0xa8u, 0xb0u, 0xb8u, 0xc0u, 0xc8u}) set32(o, mat + c, 0xffffffffu);  // no animation curve
  for (uint32_t c : {0x98u, 0x9cu, 0xa0u, 0xb4u}) setf(o, mat + c, 1.0f);
  set32(o, mat + 0xe0, 1);     // one diffuse layer using texture 0
  set32(o, mat + 0x2a0, 1);

  std::vector<Prim*> pr; for (auto& p : bl.prims) if (!p.idx.empty()) pr.push_back(&p);
  const size_t grp = o.size(); o.resize(o.size() + 0x2c);
  set32(o, grp + 0x04, static_cast<uint32_t>(pr.size())); set32(o, grp + 0x20, 1);
  const size_t desc = o.size(); o.resize(o.size() + pr.size() * 0x24u);
  const uint32_t fvf = skinned ? kFvfSkinned : kFvfRigid, stride = skinned ? 40 : 36;
  for (size_t i = 0; i < pr.size(); ++i) {
    const Prim& p = *pr[i]; const size_t d = desc + i * 0x24u;
    set32(o, d + 0x04, static_cast<uint32_t>(p.v.size())); set32(o, d + 0x0c, static_cast<uint32_t>(p.idx.size()));
    set32(o, d + 0x14, fvf); set32(o, d + 0x1c, stride);
    st.vertices += p.v.size(); st.triangles += p.idx.size() / 3;
    for (const Vert& v : p.v) { put(o, v.pos, 12); if (skinned) put(o, &v.bone, 4); put(o, v.nrm, 12); put(o, v.uv, 12); }
    put(o, p.idx.data(), p.idx.size() * 2);
    for (size_t k = 0; k < p.v.size(); ++k) { const auto id = static_cast<uint16_t>(k); put(o, &id, 2); }
  }
  if (skinned) for (uint32_t i = 0; i < nodes; ++i) {
    Bytes s(0xfc, 0); snprintf(reinterpret_cast<char*>(s.data()), 0x80, "node%u", i); set32(s, 0x80, i);
    for (int k = 0; k < 4; ++k) setf(s, 0x84 + k * 20u, 1.0f);
    for (int a = 0; a < 3; ++a) setf(s, 0x84 + 48 + a * 4u, -bones[i].bind[a]);
    set32(s, 0xc4, i); set32(s, 0xd4, 1);
    put(o, s.data(), s.size());
  }
  align(o, 16);
  return o;
}

Bytes convert_mesh(const View& f, size_t at, size_t end, const std::vector<Bone>& bones, bool attachment, MeshStats& st) {
  const auto t = piece_table(f, at, end);
  std::vector<uint32_t> owner; for (uint32_t i = 0; i < bones.size(); ++i) if (bones[i].has_mesh) owner.push_back(i);
  const bool skinned = !bones.empty() && !attachment;
  if (skinned && t.size() > owner.size()) fail("more mesh pieces than bones");
  Builder bl;
  for (size_t i = 0; i < t.size(); ++i) {
    Piece p{};
    if (skinned) {
      const uint32_t b = owner[i], l = bones[b].link < bones.size() ? bones[b].link : b;
      p.bone[0] = b; p.bone[1] = l;
      for (int a = 0; a < 3; ++a) { p.off[0][a] = bones[b].bind[a]; p.off[1][a] = bones[l].bind[a]; }
    }
    read_piece(f, t[i], i + 1 < t.size() ? t[i + 1] : end, p, skinned, bl, st);
  }
  if (bl.prims[0].idx.empty()) fail("mesh has no triangles");
  return write_cpc(bl, skinned ? bones : std::vector<Bone>{}, st);
}

std::vector<Bone> read_bones(const View& f, size_t at) {
  const uint32_t n = f.u32(at); if (n == 0 || n > 64) fail("bad bone count");
  std::vector<Bone> b(n);
  for (uint32_t i = 0; i < n; ++i) {
    const size_t q = at + 0x10 + i * 0x20u; f.u32(q + 0x1c);
    b[i].has_mesh = f.p[q]; b[i].parent = f.p[q + 1]; b[i].link = f.p[q + 4];
    if (b[i].parent != 0xff && b[i].parent >= i) fail("bone parent comes after its child");
    for (int a = 0; a < 3; ++a) b[i].bind[a] = f.f32(q + 0x10 + a * 4u) + (b[i].parent != 0xff ? b[b[i].parent].bind[a] : 0.0f);
  }
  return b;
}
}  // namespace

// Same container on both platforms: skeleton, events, animation banks, meshes, texture.
Bytes convert_model(const Bytes& in, MeshStats* stp) {
  MeshStats local, &st = stp ? *stp : local; const View f{in.data(), in.size()};
  const uint32_t na = f.u32(4), nm = f.u32(8), nt = f.u32(12), n = na + nm + nt + 2;
  if (na == 0 || na > 16 || nm > 32 || nt > 4) fail("not a model file");
  std::vector<uint32_t> off(n);
  for (uint32_t i = 0; i < n; ++i) { off[i] = f.u32(0x10 + i * 4u); if (0x10u + off[i] > in.size()) fail("offset past the end"); }
  if (nm == 0) return in;
  const auto bones = read_bones(f, 0x10 + off[0]);
  // Several detail levels can share one mesh block; keep them shared.
  std::map<uint32_t, uint32_t> moved; std::vector<uint32_t> starts(off.begin(), off.end());
  std::sort(starts.begin(), starts.end()); starts.erase(std::unique(starts.begin(), starts.end()), starts.end());
  Bytes o(in.begin(), in.begin() + 0x10 + n * 4u);
  auto next = [&](uint32_t v) { auto it = std::upper_bound(starts.begin(), starts.end(), v); return it == starts.end() ? in.size() : 0x10u + *it; };
  for (uint32_t s : starts) {
    align(o, 16); moved[s] = static_cast<uint32_t>(o.size() - 0x10);
    int mesh = -1; for (uint32_t i = 0; i < nm; ++i) if (off[2 + na + i] == s) { mesh = static_cast<int>(i); break; }
    if (mesh < 0) { put(o, f.p + 0x10 + s, next(s) - 0x10 - s); continue; }
    const auto t = piece_table(f, 0x10 + s, next(s));
    size_t owners = 0; for (auto& b : bones) owners += b.has_mesh != 0;
    // Blocks after the detail levels are single attachments (weapons) placed by one matrix.
    const bool attachment = mesh >= 4 && t.size() == 1 && owners > 1;
    const Bytes m = convert_mesh(f, 0x10 + s, next(s), bones, attachment, st);
    put(o, m.data(), m.size());
  }
  for (uint32_t i = 0; i < n; ++i) set32(o, 0x10 + i * 4u, moved[off[i]]);
  return o;
}

Bytes convert_stage(const Bytes& in, MeshStats* stp) {
  MeshStats local, &st = stp ? *stp : local; const View f{in.data(), in.size()};
  const uint32_t grid = f.u32(4); if (grid < 0x3c || grid % 4 || grid + 4 + 256 > in.size()) fail("not a stage file");
  const uint32_t words = grid / 4; std::vector<uint32_t> h(words); for (uint32_t i = 0; i < words; ++i) h[i] = f.u32(i * 4u);
  // Walk the tile table exactly as CL_Stage_UnpackTileHeader does, to know which words are meshes.
  std::vector<bool> is_off(words, false), is_mesh(words, false);
  for (uint32_t i = 1; i < 15; ++i) is_off[i] = h[i] != 0;
  is_mesh[14] = h[14] != 0;
  constexpr uint32_t kExtra = 0x80000000u; std::vector<bool> is_extra(words, false);
  uint32_t c = 15;
  for (int row = 15; row >= 0; --row) for (int col = 0; col < 16; ++col) {
    if (in[grid + 4 + row * 16 + col] == 0xff) continue;
    if (c + 2 >= words) fail("tile table is too short");
    for (uint32_t k = 0; k < 3; ++k) is_off[c + k] = h[c + k] != 0;
    is_mesh[c + 2] = h[c + 2] != 0; c += 3;
    // Up to 8 extra parts, marked by the top bit. The game steps over them; keep them in place in the table.
    for (int k = 0; k < 8 && c < words && (h[c] & kExtra); ++k, ++c) is_extra[c] = true;
  }
  std::vector<uint32_t> starts; std::map<uint32_t, bool> mesh_at;
  for (uint32_t i = 1; i < words; ++i) if (is_off[i]) {
    if (h[i] < grid || h[i] >= in.size()) fail("offset out of range at word " + std::to_string(i));
    starts.push_back(h[i]); if (is_mesh[i]) mesh_at[h[i]] = true;
  }
  for (uint32_t i = 15; i < words; ++i) if (is_extra[i]) {
    const uint32_t v = h[i] & ~kExtra;
    if (v >= grid + 4 + 256 && v < in.size() && v % 4 == 0) starts.push_back(v); else is_extra[i] = false;  // not a place in this file
  }
  std::sort(starts.begin(), starts.end()); starts.erase(std::unique(starts.begin(), starts.end()), starts.end());
  Bytes o(in.begin(), in.begin() + starts[0]); std::map<uint32_t, uint32_t> moved;
  for (size_t i = 0; i < starts.size(); ++i) {
    const uint32_t s = starts[i]; const size_t e = i + 1 < starts.size() ? starts[i + 1] : in.size();
    align(o, 16); moved[s] = static_cast<uint32_t>(o.size());
    if (!mesh_at.count(s)) { put(o, f.p + s, e - s); continue; }
    const Bytes m = convert_mesh(f, s, e, {}, false, st); put(o, m.data(), m.size());
  }
  for (uint32_t i = 1; i < words; ++i) if (is_off[i]) set32(o, i * 4u, moved[h[i]]); else if (is_extra[i]) set32(o, i * 4u, moved[h[i] & ~kExtra] | kExtra);
  return o;
}
}  // namespace ps2
