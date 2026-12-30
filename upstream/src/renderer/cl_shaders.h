#pragma once
// Android: the Vita port's Cg shaders rewritten in GLSL ES 3.00, same inputs, uniforms and maths.
// Original: dtwnkhung/chaos-legion-vita-port, src/renderer/cl_shaders.h (MIT, (c) 2026 dtwnkhung).
// u_wvp arrives in D3D row order, so GLSL sees its transpose and "u_wvp * v" equals D3D's v * M.
// D3D depth runs 0..w and GL depth -w..w, hence the z change after the transform.
namespace cl_vita {

#define CL_GLSL_VS_COMMON \
"uniform mat4 u_wvp;\n" \
"uniform vec4 u_c04_diffuse, u_c06_ambient, u_c08_light_dir, u_c09_light_color, u_emissive_flags, u_vtx_flags;\n" \
"out vec4 v_color; out vec2 v_uv0; out float v_fog; out vec2 v_uv1;\n" \
"void finish(vec3 pos, vec3 nrm, vec4 in_color, vec2 in_uv0, vec2 in_uv1) {\n" \
"  vec4 clip = u_wvp * vec4(pos, 1.0);\n" \
"  gl_Position = vec4(clip.xy, 2.0 * clip.z - clip.w, clip.w);\n" \
"  float lighting_en = u_emissive_flags.x, has_diff = u_vtx_flags.x;\n" \
"  int s0_mode = int(u_emissive_flags.y + 0.5);\n" \
"  vec3 mat_diff = mix(u_c04_diffuse.rgb, in_color.rgb, u_vtx_flags.y);\n" \
"  vec3 mat_amb = mix(vec3(1.0), in_color.rgb, u_vtx_flags.z);\n" \
"  vec3 mat_emis = mix(u_c06_ambient.www, in_color.rgb, u_vtx_flags.w);\n" \
"  float lit_a = mix(u_c04_diffuse.a, in_color.a, u_vtx_flags.y);\n" \
"  float unlit_a = mix(u_c04_diffuse.a, in_color.a, has_diff);\n" \
"  float out_a = mix(unlit_a, lit_a, lighting_en);\n" \
"  float n2 = dot(nrm, nrm);\n" \
"  vec3 n = n2 > 1e-8 ? nrm * inversesqrt(n2) : vec3(0.0, 1.0, 0.0);\n" \
"  float ndotl = max(dot(n, u_c08_light_dir.xyz), 0.0);\n" \
"  vec3 lit = clamp(mat_emis + u_c06_ambient.rgb * mat_amb + mat_diff * u_c09_light_color.rgb * ndotl, 0.0, 1.0);\n" \
"  vec3 unlit = mix(u_c04_diffuse.rgb, in_color.rgb, has_diff);\n" \
"  vec3 base = mix(unlit, lit, lighting_en);\n" \
"  if ((s0_mode & 1) != 0) base = vec3(1.0);\n" \
"  if ((s0_mode & 2) != 0) out_a = 1.0;\n" \
"  v_color = vec4(base * u_c09_light_color.w, clamp(out_a, 0.0, 1.0));\n" \
"  v_uv0 = (s0_mode & 4) != 0 ? in_uv1 : in_uv0;\n" \
"  v_uv1 = (s0_mode & 8) != 0 ? in_uv1 : in_uv0;\n" \
"  float fog = clamp((u_emissive_flags.w - clip.w) * u_emissive_flags.z, 0.0, 1.0);\n" \
"  v_fog = mix(1.0, fog, u_c08_light_dir.w);\n" \
"}\n"

inline constexpr const char* kVsStandardCg =
"#version 300 es\nprecision highp float; precision highp int;\n"
"in vec3 in_pos; in vec3 in_normal; in vec4 in_color; in vec2 in_uv0; in vec2 in_uv1;\n"
CL_GLSL_VS_COMMON
"void main() { finish(in_pos, in_normal, in_color, in_uv0, in_uv1); }\n";

inline constexpr const char* kVsSkinnedCg =
"#version 300 es\nprecision highp float; precision highp int;\n"
"in vec3 in_pos; in vec3 in_normal; in vec4 in_color; in vec2 in_uv0; in vec2 in_uv1; in vec4 in_weights; in vec4 in_bone_idx;\n"
"uniform vec4 u_bones[72];\n"
CL_GLSL_VS_COMMON
"void main() {\n"
"  vec4 b0 = vec4(0.0), b1 = vec4(0.0), b2 = vec4(0.0);\n"
"  for (int k = 0; k < 4; ++k) {\n"
"    float w = in_weights[k];\n"
"    if (k > 0 && w <= 0.0) break;\n"
"    int i = int(clamp(floor(in_bone_idx[k] + 0.5), 0.0, 69.0));\n"
"    b0 += u_bones[i] * w; b1 += u_bones[i + 1] * w; b2 += u_bones[i + 2] * w;\n"
"  }\n"
"  vec4 p = vec4(in_pos, 1.0);\n"
"  finish(vec3(dot(p, b0), dot(p, b1), dot(p, b2)),\n"
"         vec3(dot(in_normal, b0.xyz), dot(in_normal, b1.xyz), dot(in_normal, b2.xyz)), in_color, in_uv0, in_uv1);\n"
"}\n";

#define CL_GLSL_FS_HEAD \
"#version 300 es\nprecision highp float;\n" \
"in vec4 v_color; in vec2 v_uv0; in float v_fog; in vec2 v_uv1; out vec4 o_color;\n" \
"uniform sampler2D u_tex0; uniform sampler2D u_tex1; uniform vec4 u_fog_color, u_alpha_test, u_tss_mode;\n"

// Second texture stage: 4 modulate, 5 modulate2x, 7 add, 8 addsigned, 24 dotproduct3.
#define CL_GLSL_STAGE1 \
"void stage1(inout vec3 rgb, inout float a) {\n" \
"  if (u_tss_mode.y < 0.5) return;\n" \
"  vec4 t = texture(u_tex1, v_uv1); t = mix(t, 1.0 - t, u_tss_mode.z);\n" \
"  int op = int(u_tss_mode.y + 0.5), aop = int(u_tss_mode.w + 0.5);\n" \
"  if (op <= 4) rgb *= t.rgb;\n" \
"  else if (op == 5) rgb *= t.rgb * 2.0;\n" \
"  else if (op <= 7) rgb += t.rgb;\n" \
"  else if (op == 8) rgb += t.rgb - 0.5;\n" \
"  else rgb = vec3(dot(t.rgb * 2.0 - 1.0, rgb * 2.0 - 1.0));\n" \
"  rgb = clamp(rgb, 0.0, 1.0);\n" \
"  if (aop == 4) a *= t.a; else if (aop == 7) a += t.a; else if (aop == 8) a += t.a - 0.5;\n" \
"  a = clamp(a, 0.0, 1.0);\n" \
"}\n"

// The soft light beside a whole 4:3 picture on a wider screen: the picture's own colours near that edge, averaged over a
// large patch for each of a few rows and blended between them, dim at the border and black at the screen's edge.
// Drawn without vertex data: 12 rows x 2 triangles for each of the two sides.
inline constexpr const char* kVsSideGlow =
"#version 300 es\nprecision highp float; precision highp int; precision highp sampler2D;\n"
"uniform sampler2D u_tex0; uniform vec4 u_pic, u_uv, u_side, u_col;\n"  // u_pic: top, low, z, 0; u_uv: u0,u1,v0,v1; u_side: inner x left, right, outer x left, right (clip space)
"out vec3 v_glow; out float v_out;\n"
"void main() {\n"
"  int side = gl_VertexID / 72, k = (gl_VertexID % 72) / 6, c = gl_VertexID % 6;\n"
"  float t = (c == 0 || c == 1 || c == 3) ? 0.0 : 1.0;\n"
"  v_out = (c == 0 || c == 2 || c == 5) ? 0.0 : 1.0;\n"
"  float row = (float(k) + t) / 12.0;\n"
"  vec3 sum = vec3(0.0); float all = 0.0;\n"
"  for (int j = -5; j <= 5; ++j) for (int i = 0; i < 6; ++i) {\n"
"    float dv = float(j) / 5.0, du = (float(i) + 0.5) / 6.0;\n"
"    float v = clamp(row + dv * 0.25, 0.01, 0.99), u = 0.01 + du * 0.24;\n"
"    if (side == 1) u = 1.0 - u;\n"
"    float w = exp(-2.5 * dv * dv) * (1.0 - 0.7 * du);\n"
"    sum += textureLod(u_tex0, vec2(mix(u_uv.x, u_uv.y, u), mix(u_uv.z, u_uv.w, v)), 0.0).rgb * w; all += w;\n"
"  }\n"
"  v_glow = sum / all * u_col.rgb;\n"
"  float x = side == 0 ? mix(u_side.x, u_side.z, v_out) : mix(u_side.y, u_side.w, v_out);\n"
"  gl_Position = vec4(x, mix(u_pic.x, u_pic.y, row), u_pic.z, 1.0);\n"
"}\n";
inline constexpr const char* kFsSideGlow =
"#version 300 es\nprecision highp float;\n"
"uniform vec4 u_col; in vec3 v_glow; in float v_out; out vec4 o_color;\n"
"void main() {\n"
"  float f = 1.0 - v_out, n = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715)))) - 0.5;\n"  // a grain of noise hides colour steps
"  o_color = vec4(clamp(v_glow * 0.5 * f * sqrt(f) + n / 255.0, 0.0, 1.0), u_col.a);\n"
"}\n";

inline constexpr const char* kFsBlendedNoFogCg = CL_GLSL_FS_HEAD
"void main() { vec4 t = texture(u_tex0, v_uv0); o_color = vec4(clamp(t.rgb * v_color.rgb, 0.0, 1.0), t.a * v_color.a); }\n";

inline constexpr const char* kFsOpaqueCg = CL_GLSL_FS_HEAD
"void main() { vec4 t = texture(u_tex0, v_uv0);\n"
"  o_color = vec4(mix(u_fog_color.rgb, clamp(t.rgb * v_color.rgb, 0.0, 1.0), v_fog), t.a * v_color.a * u_fog_color.w); }\n";

inline constexpr const char* kFsAlphaGreaterCg = CL_GLSL_FS_HEAD
"void main() { vec4 t = texture(u_tex0, v_uv0); float a = t.a * v_color.a;\n"
"  if (a <= u_fog_color.w) discard;\n"
"  o_color = vec4(mix(u_fog_color.rgb, clamp(t.rgb * v_color.rgb, 0.0, 1.0), v_fog), a); }\n";

inline constexpr const char* kFsTssOpaqueCg = CL_GLSL_FS_HEAD CL_GLSL_STAGE1
"void main() { vec4 t = texture(u_tex0, v_uv0);\n"
"  float a = mix(1.0, t.a, u_tss_mode.x) * v_color.a * u_fog_color.w;\n"
"  vec3 rgb = clamp(t.rgb * v_color.rgb, 0.0, 1.0); stage1(rgb, a);\n"
"  o_color = vec4(mix(u_fog_color.rgb, rgb, v_fog), a); }\n";

// Adds every D3D8 alpha comparison: 1 never, 2 less, 3 equal, 4 lessequal, 5 greater, 6 notequal, 7 greaterequal.
inline constexpr const char* kFsStandardCg = CL_GLSL_FS_HEAD CL_GLSL_STAGE1
"void main() { vec4 t = texture(u_tex0, v_uv0);\n"
"  float a = mix(1.0, t.a, u_tss_mode.x) * v_color.a * u_fog_color.w;\n"
"  vec3 rgb = clamp(t.rgb * v_color.rgb, 0.0, 1.0); stage1(rgb, a);\n"
"  if (u_alpha_test.x > 0.5) {\n"
"    float r = u_alpha_test.z, e = u_alpha_test.w; int op = int(u_alpha_test.y + 0.5);\n"
"    bool keep = op == 1 ? false : op == 2 ? a <= r - e : op == 3 ? abs(a - r) <= 2.0 * e : op == 4 ? a <= r + e\n"
"              : op == 5 ? a >= r + e : op == 6 ? abs(a - r) >= 2.0 * e : op == 7 ? a >= r - e : true;\n"
"    if (!keep) discard;\n"
"  }\n"
"  o_color = vec4(mix(u_fog_color.rgb, rgb, v_fog), a); }\n";

}  // namespace cl_vita
