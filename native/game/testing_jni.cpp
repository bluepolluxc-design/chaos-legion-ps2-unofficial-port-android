// Lets app/testing/.../Testing.java start the test player. Not part of builds for players.
#include <jni.h>
#include "autopilot.h"
#include "watch.h"
namespace cl_decomp { extern int g_android_test_mission, g_android_test_part; }
#define TEST(ret, name) extern "C" JNIEXPORT ret JNICALL Java_dev_chaosport_legion_Testing_##name
TEST(jint, helper)(JNIEnv*, jclass) { return autopilot_state(); }
TEST(void, mission)(JNIEnv*, jclass, jint mission, jint part, jboolean keep) {
  if (mission < 1 || mission > 14) return;
  cl_decomp::g_android_test_mission = mission; cl_decomp::g_android_test_part = part >= 1 && (part <= 39 || part % 100 == 0) ? part : 0;
  if (!keep) autopilot_no_saves();
}
TEST(void, autopilot)(JNIEnv*, jclass, jint mode) { autopilot_set_mode(mode); watch_set(mode != 0); }
