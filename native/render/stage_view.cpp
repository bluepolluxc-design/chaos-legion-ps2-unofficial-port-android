#include "stage_view.h"
#include "tim2.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <stdexcept>
namespace {
using Bytes = std::vector<unsigned char>;
uint32_t u32(const Bytes& b, size_t o) { if (o + 4 > b.size()) throw std::runtime_error("stage file is damaged"); uint32_t v; memcpy(&v, &b[o], 4); return v; }
Bytes read_all(const std::string& p) {
  FILE* f = fopen(p.c_str(), "rb"); if (!f) throw std::runtime_error("not found: " + p);
  Bytes b; unsigned char tmp[65536]; size_t n; while ((n = fread(tmp, 1, sizeof tmp, f)) > 0) b.insert(b.end(), tmp, tmp + n);
  fclose(f); return b;
}
const char* kVs = R"(#version 300 es
layout(location=0) in vec3 pos; layout(location=1) in vec3 nrm; layout(location=2) in vec2 uv;
uniform mat4 mvp; uniform vec3 at; uniform float lit; out vec2 t; out float light;
void main() { t = uv; gl_Position = mvp * vec4(pos + at, 1.0);
  float d = max(dot(normalize(nrm + vec3(1e-6)), normalize(vec3(0.4, -0.8, 0.45))), 0.0);
  light = mix(1.0, 0.85 + 0.55 * d, lit); })";
const char* kFs = R"(#version 300 es
precision mediump float; in vec2 t; in float light; uniform sampler2D tex; out vec4 color;
void main() { vec4 c = texture(tex, t); if (c.a < 0.1) discard; color = vec4(c.rgb * light, 1.0); })";
GLuint shader(GLenum kind, const char* src) {
  const GLuint s = glCreateShader(kind); glShaderSource(s, 1, &src, nullptr); glCompileShader(s);
  GLint ok = 0; glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
  if (!ok) { char log[512] = {}; glGetShaderInfoLog(s, sizeof log, nullptr, log); glDeleteShader(s); throw std::runtime_error(std::string("shader: ") + log); }
  return s;
}
GLuint texture(const Bytes& b, size_t at, size_t end) {
  if (at >= end || end > b.size()) throw std::runtime_error("stage has no texture");
  const Image m = decode_tim2(&b[at], end - at);
  GLuint t; glGenTextures(1, &t); glBindTexture(GL_TEXTURE_2D, t);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, m.w, m.h, 0, GL_RGBA, GL_UNSIGNED_BYTE, m.rgba.data());
  // Many surfaces share one sheet, so the smallest mip levels would mix neighbours.
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 3); glGenerateMipmap(GL_TEXTURE_2D);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  return t;
}
void mul(float* o, const float* a, const float* b) {  // column-major a*b
  float t[16]; for (int c = 0; c < 4; ++c) for (int r = 0; r < 4; ++r) { t[c*4+r] = 0; for (int k = 0; k < 4; ++k) t[c*4+r] += a[k*4+r] * b[c*4+k]; }
  memcpy(o, t, sizeof t);
}
}  // namespace

void StageView::drop() {
  for (auto* v : {&tiles_, &sky_}) { for (Part& p : *v) { glDeleteVertexArrays(1, &p.vao); glDeleteBuffers(1, &p.vbo); glDeleteBuffers(1, &p.ibo); } v->clear(); }
  glDeleteTextures(2, tex_); tex_[0] = tex_[1] = 0; triangles_ = 0;
}

// Reads the prebuilt mesh block the converter writes (see native/ps2/mesh.cpp).
void StageView::add_parts(const Bytes& b, size_t m, const float at[3], std::vector<Part>& to, float lo[3], float hi[3]) {
  const size_t obj = m + u32(b, m + 0x28);
  if (u32(b, m + 0x2c) != 1 || u32(b, obj + 0x12c) != 1) throw std::runtime_error("unexpected mesh block");
  const size_t grp = m + 0x58 + size_t(u32(b, m + 4)) * 0xe8 + 0x180 + size_t(u32(b, m + 0x34)) * 0x2a4 + size_t(u32(b, m + 0x3c)) * 0x194;
  const uint32_t n = u32(b, grp + 4); size_t d = grp + 0x2c + size_t(n) * 0x24;
  if (n > 64) throw std::runtime_error("unexpected mesh block");
  for (uint32_t i = 0; i < n; ++i) {
    const size_t e = grp + 0x2c + i * 0x24u; const size_t vc = u32(b, e + 4), ic = u32(b, e + 12);
    if (u32(b, e + 0x1c) != 36 || vc > 65536 || ic > (1u << 24) || d + vc * 36 + ic * 2 + vc * 2 > b.size()) throw std::runtime_error("unexpected vertex data");
    for (size_t k = 0; k < ic; ++k) { uint16_t x; memcpy(&x, &b[d + vc * 36 + k * 2], 2); if (x >= vc) throw std::runtime_error("bad vertex number"); }
    for (size_t k = 0; k < vc; ++k) { float p[3]; memcpy(p, &b[d + k * 36], 12); for (int a = 0; a < 3; ++a) { lo[a] = std::min(lo[a], p[a] + at[a]); hi[a] = std::max(hi[a], p[a] + at[a]); } }
    Part p; p.count = static_cast<GLsizei>(ic); memcpy(p.at, at, 12);
    glGenVertexArrays(1, &p.vao); glBindVertexArray(p.vao);
    glGenBuffers(1, &p.vbo); glBindBuffer(GL_ARRAY_BUFFER, p.vbo); glBufferData(GL_ARRAY_BUFFER, vc * 36, &b[d], GL_STATIC_DRAW);
    glGenBuffers(1, &p.ibo); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, p.ibo); glBufferData(GL_ELEMENT_ARRAY_BUFFER, ic * 2, &b[d + vc * 36], GL_STATIC_DRAW);
    const int size[3] = {3, 3, 2}; for (GLuint a = 0; a < 3; ++a) { glEnableVertexAttribArray(a); glVertexAttribPointer(a, size[a], GL_FLOAT, GL_FALSE, 36, reinterpret_cast<void*>(size_t(a) * 12)); }
    glBindVertexArray(0); to.push_back(p); triangles_ += static_cast<int>(ic / 3);
    d += vc * 36 + ic * 2 + vc * 2;
  }
}

std::string StageView::load(const std::string& path) {
  drop();
  try {
    if (!program_) {
      const GLuint v = shader(GL_VERTEX_SHADER, kVs), f = shader(GL_FRAGMENT_SHADER, kFs);
      program_ = glCreateProgram(); glAttachShader(program_, v); glAttachShader(program_, f); glLinkProgram(program_); glDeleteShader(v); glDeleteShader(f);
      GLint ok = 0; glGetProgramiv(program_, GL_LINK_STATUS, &ok); if (!ok) { glDeleteProgram(program_); program_ = 0; throw std::runtime_error("shader link failed"); }
      u_mvp_ = glGetUniformLocation(program_, "mvp"); u_at_ = glGetUniformLocation(program_, "at"); u_lit_ = glGetUniformLocation(program_, "lit");
    }
    const Bytes b = read_all(path);
    const size_t grid = u32(b, 4), t0 = u32(b, 0x30), t1 = u32(b, 0x34), sky = u32(b, 0x38);
    if (grid + 260 > b.size()) throw std::runtime_error("stage file is damaged");
    float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f}, slo[3] = {}, shi[3] = {};
    size_t c = 15;
    for (int row = 15; row >= 0; --row) for (int col = 0; col < 16; ++col) {
      if (b[grid + 4 + row * 16 + col] == 0xff) continue;
      const uint32_t mesh = u32(b, (c + 2) * 4); c += 3;
      for (int k = 0; k < 8 && (u32(b, c * 4) & 0x80000000u); ++k) ++c;  // extra parts, which the game skips too
      const float at[3] = {col * 128.0f - 1024.0f, 0, row * 128.0f - 1024.0f};
      if (mesh) add_parts(b, mesh, at, tiles_, lo, hi);
    }
    if (tiles_.empty()) throw std::runtime_error("stage has no scenery");
    tex_[0] = texture(b, t0, b.size());  // stage 00's two textures overlap by 16 bytes
    const float zero[3] = {};
    if (sky) { add_parts(b, sky, zero, sky_, slo, shi); tex_[1] = texture(b, t1, b.size()); }
    float r = 0; for (int a = 0; a < 3; ++a) { center_[a] = (lo[a] + hi[a]) / 2; r += (hi[a] - lo[a]) * (hi[a] - lo[a]); }
    radius_ = std::max(1.0f, std::sqrt(r) / 2); dist_ = radius_ * 1.5f; yaw_ = 0.7f; pitch_ = 0.6f;
  } catch (const std::exception& e) { drop(); return e.what(); }
  while (glGetError() != GL_NO_ERROR) {}
  return "";
}
void StageView::turn(float dx, float dy) { yaw_ = std::remainder(yaw_ + dx * 3.0f, 6.2831853f); pitch_ = std::min(1.55f, std::max(-1.0f, pitch_ + dy * 3.0f)); }
void StageView::zoom(float f) { if (f > 0) dist_ = std::min(radius_ * 4, std::max(radius_ * 0.02f, dist_ / f)); }
void StageView::move(float dx, float dy) {  // slide over the ground
  const float s = dist_ * 1.0f, cy = std::cos(yaw_), sy = std::sin(yaw_);
  center_[0] += (-dx * cy + dy * sy) * s; center_[2] += (dx * sy + dy * cy) * s;
}
void StageView::draw() {
  glViewport(0, 0, w_, h_); glDepthMask(GL_TRUE); glClearColor(0.09f, 0.1f, 0.13f, 1); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
  if (!program_ || tiles_.empty()) return;
  // World Y points down. Camera basis: forward f, right r, up u.
  const float cp = std::cos(pitch_), sp = std::sin(pitch_), sy = std::sin(yaw_), cy = std::cos(yaw_);
  const float f[3] = {sy * cp, sp, cy * cp}, r[3] = {cy, 0, -sy};
  const float u[3] = {r[1]*f[2]-r[2]*f[1], r[2]*f[0]-r[0]*f[2], r[0]*f[1]-r[1]*f[0]};
  float eye[3]; for (int a = 0; a < 3; ++a) eye[a] = center_[a] - f[a] * dist_;
  auto dot = [&](const float* v) { return v[0]*eye[0] + v[1]*eye[1] + v[2]*eye[2]; };
  const float view[16] = {r[0], u[0], -f[0], 0, r[1], u[1], -f[1], 0, r[2], u[2], -f[2], 0, -dot(r), -dot(u), dot(f), 1};
  const float zn = std::max(0.2f, dist_ * 0.01f), zf = dist_ + radius_ * 4, k = 1.0f / std::tan(0.45f), aspect = static_cast<float>(w_) / std::max(1, h_);
  auto project = [&](float n, float z, const float* v, float* out) {
    const float p[16] = {k / aspect, 0, 0, 0, 0, k, 0, 0, 0, 0, -(z + n) / (z - n), -1, 0, 0, -2 * z * n / (z - n), 0}; mul(out, p, v);
  };
  float mvp[16]; project(zn, zf, view, mvp);
  glUseProgram(program_); glUniformMatrix4fv(u_mvp_, 1, GL_FALSE, mvp); glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LEQUAL); glDisable(GL_CULL_FACE); glDisable(GL_BLEND); glActiveTexture(GL_TEXTURE0);
  auto parts = [&](const std::vector<Part>& v, GLuint t, float lit) {
    glBindTexture(GL_TEXTURE_2D, t); glUniform1f(u_lit_, lit);
    for (const Part& p : v) { glUniform3fv(u_at_, 1, p.at); glBindVertexArray(p.vao); glDrawElements(GL_TRIANGLES, p.count, GL_UNSIGNED_SHORT, nullptr); }
  };
  if (!sky_.empty()) {  // the sky follows the camera and never hides anything
    float sp4[16], sv[16]; memcpy(sv, view, sizeof sv); sv[12] = sv[13] = sv[14] = 0; project(10, 40000, sv, sp4);
    glUniformMatrix4fv(u_mvp_, 1, GL_FALSE, sp4); glDisable(GL_DEPTH_TEST); parts(sky_, tex_[1], 0); glEnable(GL_DEPTH_TEST); glUniformMatrix4fv(u_mvp_, 1, GL_FALSE, mvp);
  }
  parts(tiles_, tex_[0], 1); glBindVertexArray(0);
}
