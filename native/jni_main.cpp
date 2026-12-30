#include <jni.h>
#include <cmath>
#include <string>
#include "cl_platform.h"
#include "cl_types.h"
#include "android_platform.h"
#include "ps2/convert.h"
#include "render/stage_view.h"
#include <exception>

namespace cl_decomp {
extern "C" uint32_t CL_CDECL CL_VfsGetFileSize(const char* path);
extern "C" float* CL_STDCALL CL_Mat4_RotZ(float* out, float angle);
extern "C" uint32_t CL_CDECL CL_MainGameInit(void);
}

extern "C" JNIEXPORT jstring JNICALL
Java_dev_chaosport_legion_MainActivity_status(JNIEnv* env, jclass, jstring dir, jstring save) {
  const char* d = env->GetStringUTFChars(dir, nullptr);
  if (!d) return nullptr;
  const char* v = env->GetStringUTFChars(save, nullptr);
  if (!v) { env->ReleaseStringUTFChars(dir, d); return nullptr; }
  android_platform_set_roots(d, v);
  env->ReleaseStringUTFChars(save, v);
  env->ReleaseStringUTFChars(dir, d);

  std::string s = "Game code loaded (" + std::to_string(sizeof(void*) * 8) + "-bit)\n";
  float m[16] = {};
  cl_decomp::CL_Mat4_RotZ(m, 1.0f);
  int probe = 0;
  const bool math = std::fabs(m[0] - std::cos(1.0f)) < 1e-4f && std::fabs(m[15] - 1.0f) < 1e-6f;
  const bool ptr = cl_decomp::cl_ptr32_decode<int>(cl_decomp::cl_ptr32_encode(&probe)) == &probe;
  s += std::string("Self-check, maths: ") + (math ? "OK" : "FAILED") + "\n";
  s += std::string("Self-check, 64-bit pointers: ") + (ptr ? "OK" : "FAILED") + "\n\nGame data:\n";
  static const char* const files[] = {"CLDIP.DAT", "ENG_LAN.dat", "config.txt", "BG\\ST01.PAC",
                                      "ALG\\P76.ALG", "TIM\\PERM_CL8.TM2", "sound\\se\\sy_com.gsd"};
  for (const char* f : files) {
    const uint32_t n = cl_decomp::CL_VfsGetFileSize(f);
    s += std::string("  ") + f + ": " +
         (n == 0xffffffffU || n == 0 ? "missing" : std::to_string(n) + " bytes") + "\n";
  }
  cl_decomp::cl_plat_log("%s", s.c_str());
  return env->NewStringUTF(s.c_str());
}

// Runs on a worker thread; reports progress through MainActivity.progress(done, total, name).
extern "C" JNIEXPORT jstring JNICALL
Java_dev_chaosport_legion_MainActivity_convert(JNIEnv* env, jobject self, jstring source, jstring out) {
  const char* a = env->GetStringUTFChars(source, nullptr);
  if (!a) return nullptr;
  const std::string src = a; env->ReleaseStringUTFChars(source, a);
  const char* b = env->GetStringUTFChars(out, nullptr);
  if (!b) return nullptr;
  const std::string dst = b; env->ReleaseStringUTFChars(out, b);
  const jclass c = env->GetObjectClass(self);
  const jmethodID m = env->GetMethodID(c, "progress", "(IILjava/lang/String;)V");
  if (!m) return nullptr;
  std::string s;
  try {
    const ps2::Report r = ps2::convert_disc(src, dst, [&](int done, int total, const char* name) {
      const jstring n = env->NewStringUTF(name);
      if (!n) return;
      env->CallVoidMethod(self, m, done, total, n);
      env->DeleteLocalRef(n);
    });
    s = "Converted " + std::to_string(r.written) + " files, " + std::to_string(r.failed) + " failed.\n" +
        "Meshes: " + std::to_string(r.mesh.triangles) + " triangles, " + std::to_string(r.mesh.unread_bytes) + " bytes not understood.\n" + r.log;
  } catch (const std::exception& e) { s = std::string("Conversion stopped: ") + e.what() + "\n"; }
  cl_decomp::cl_plat_log("%s", s.c_str());
  return env->NewStringUTF(s.c_str());
}

// Stage viewer. Every call comes from the GLSurfaceView render thread.
static StageView g_view;
#define VIEW(ret, name) extern "C" JNIEXPORT ret JNICALL Java_dev_chaosport_legion_StageActivity_##name
VIEW(void, glCreated)(JNIEnv*, jclass) { g_view.gl_lost(); }
VIEW(void, glSize)(JNIEnv*, jclass, jint w, jint h) { g_view.resize(w, h); }
VIEW(jstring, glLoad)(JNIEnv* env, jclass, jstring path) {
  const char* p = env->GetStringUTFChars(path, nullptr);
  if (!p) return nullptr;
  const std::string f = p; env->ReleaseStringUTFChars(path, p);
  const std::string e = g_view.load(f);
  return env->NewStringUTF((e.empty() ? std::to_string(g_view.triangles()) + " triangles" : "Could not show it: " + e).c_str());
}
VIEW(void, glInput)(JNIEnv*, jclass, jfloat turn_x, jfloat turn_y, jfloat move_x, jfloat move_y, jfloat zoom) {
  g_view.turn(turn_x, turn_y); g_view.move(move_x, move_y); g_view.zoom(zoom);
}
VIEW(void, glDraw)(JNIEnv*, jclass) { g_view.draw(); }
