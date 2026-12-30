#!/usr/bin/env bash
# Builds the app for players: without the test player, own app id, own name, licence texts, release key.
# The key is NOT part of this source. Usage: RELEASE_KEY=/path/release.p12 RELEASE_PASS_FILE=/path/password.txt ./build-public.sh
set -euo pipefail
cd "$(dirname "$0")"
: "${RELEASE_KEY:?path of the release key}" "${RELEASE_PASS_FILE:?file with its password}"
BT=${BUILD_TOOLS:-/opt/android/android-16}
JAR=${PLATFORM:-/opt/android/android-36}/android.jar
VERSION=$(grep -o -- '--version-code [0-9]* --version-name [0-9.]*' build.sh)
NAME=${VERSION##* }; OUT=build/legion-port-$NAME.apk; P=build/public; B=build/players
# TEST_COPY=1: the same app id and key, but with the test player, to test saves in the installed app. Never give this to players.
LABEL="Legion Port"; DEBUG=
if [ "${TEST_COPY:-0}" = 1 ]; then
  B=build; P=build/test-copy; OUT=build/TEST-COPY-not-for-players-$NAME.apk; LABEL="Legion Port TEST COPY"; DEBUG=--debug-mode; ./build.sh
else EDITION=players ./build.sh; fi
rm -rf $P; mkdir -p $P/assets/licences
sed "s/Legion Port (dev)/$LABEL/" app/AndroidManifest.xml > $P/AndroidManifest.xml
cp upstream/LICENSE $P/assets/licences/chaos-legion-vita-port.txt
cat upstream/libmpeg2/NOTICE upstream/libmpeg2/LICENSE > $P/assets/licences/libmpeg2.txt
"$BT/aapt2" link -o $P/base.apk $B/res.zip -I "$JAR" --manifest $P/AndroidManifest.xml -A $P/assets \
  $DEBUG --rename-manifest-package chaosport.legion.unofficial --min-sdk-version 24 --target-sdk-version 36 $VERSION
if [ "${TEST_COPY:-0}" != 1 ]; then
# Nothing of the test player may be left: no names and no texts of it, in the game code or the app code.
for f in $B/arm64/libchaoslegion.so $B/apk/lib/arm64-v8a/libchaoslegion.so $B/apk/classes.dex; do
  for w in autopilot 'test player' g_android_test 'test key' 'test start' 'test run' watch_draw watch_set 'auto: '; do
    if strings -a $f | grep -qF -- "$w"; then echo "STOP: '$w' found in $f" >&2; exit 1; fi
  done
done
fi
(cd $B/apk && zip -q -0 -r "$OLDPWD/$P/base.apk" classes.dex lib)
"$BT/zipalign" -f -P 16 4 $P/base.apk $P/aligned.apk
"$BT/apksigner" sign --ks "$RELEASE_KEY" --ks-type PKCS12 --ks-pass "file:$RELEASE_PASS_FILE" --out "$OUT" $P/aligned.apk
"$BT/apksigner" verify --print-certs "$OUT"
