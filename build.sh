#!/usr/bin/env bash
# Builds build/legion-port-dev.apk, with the test player (native/game/autopilot.cpp, app/testing).
# EDITION=players: builds the app without it into build/players, for build-public.sh to pack.
# Needs cmake, ninja, a JDK and:
#   ANDROID_NDK (r28c), BUILD_TOOLS (36.0.0), PLATFORM (android-36)
set -euo pipefail
cd "$(dirname "$0")"
NDK=${ANDROID_NDK:-/opt/android/android-ndk-r28c}
BT=${BUILD_TOOLS:-/opt/android/android-16}
JAR=${PLATFORM:-/opt/android/android-36}/android.jar
OUT=build/legion-port-dev.apk
if [ "${EDITION:-dev}" = players ]; then B=build/players; TESTING=OFF; EXTRA=app/players; else B=build; TESTING=ON; EXTRA=app/testing; fi
mkdir -p "$B"
cmake -S native -B $B/arm64 -DTESTING=$TESTING -G Ninja -DCMAKE_TOOLCHAIN_FILE="$NDK/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-24 -DANDROID_STL=c++_static -DCMAKE_BUILD_TYPE=Release
cmake --build $B/arm64
rm -rf $B/apk $B/classes; mkdir -p $B/apk/lib/arm64-v8a $B/classes $B/gen
"$BT/aapt2" compile --dir app/res -o $B/res.zip
"$BT/aapt2" link -o $B/base.apk $B/res.zip -I "$JAR" --manifest app/AndroidManifest.xml --java $B/gen \
  --min-sdk-version 24 --target-sdk-version 36 --version-code 38 --version-name 0.38
javac -source 8 -target 8 -Xlint:-options -bootclasspath "$JAR" -d $B/classes $(find app/java $EXTRA $B/gen -name '*.java')
"$BT/d8" --release --min-api 24 --lib "$JAR" --output $B/apk $(find $B/classes -name '*.class')
STRIP=$(ls "$NDK"/toolchains/llvm/prebuilt/*/bin/llvm-strip | head -1)
"$STRIP" -o $B/apk/lib/arm64-v8a/libchaoslegion.so $B/arm64/libchaoslegion.so
(cd $B/apk && zip -q -0 -r ../base.apk classes.dex lib)
"$BT/zipalign" -f -P 16 4 $B/base.apk $B/aligned.apk
if [ $TESTING = OFF ]; then exit 0; fi  # build-public.sh packs and signs it
# Development-only key. Reuse the same file so new builds install over old ones.
[ -f dev.keystore ] || keytool -genkeypair -keystore dev.keystore -storepass android -keypass android \
  -alias dev -dname CN=dev -keyalg RSA -keysize 2048 -validity 10000 2>/dev/null
"$BT/apksigner" sign --ks dev.keystore --ks-pass pass:android --out "$OUT" $B/aligned.apk
"$BT/apksigner" verify "$OUT"
ls -l "$OUT"
