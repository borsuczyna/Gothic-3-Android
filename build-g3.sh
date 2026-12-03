#!/data/data/com.termux/files/usr/bin/bash
# Builds the APK in Termux, the same way as build-gothic.sh of OpenGothic-Android.
# The first run configures CMake with the toolchain of the OpenGothic-Android build (~/OpenGothic-Android/build/android).
set -e
OUT=/storage/emulated/0/Download
SRC="$(cd "$(dirname "$0")" && pwd)"
OG_CACHE=~/OpenGothic-Android/build/android/CMakeCache.txt
TEMPEST_COMMIT=e2133a2f866e2246bcd76ae456630b1feb763000
export CMAKE_POLICY_VERSION_MINIMUM=3.5
cd "$SRC"

# Tempest: the same commit as OpenGothic-Android (patched by CMake with patches/tempest-opengothic.patch)
if [ ! -f lib/Tempest/Engine/CMakeLists.txt ]; then
  echo "== Pobieram Tempest ($TEMPEST_COMMIT)"
  rm -rf lib/Tempest
  git clone --filter=blob:none --no-checkout https://github.com/Try/Tempest.git lib/Tempest
  git -C lib/Tempest checkout -q "$TEMPEST_COMMIT"
fi

if [ ! -f build/android/CMakeCache.txt ]; then
  if [ ! -f "$OG_CACHE" ]; then
    echo "Brak $OG_CACHE - najpierw zbuduj OpenGothic-Android albo podaj toolchain NDK recznie." >&2
    exit 1
  fi
  get() { grep "^$1:" "$OG_CACHE" | head -1 | cut -d= -f2-; }
  ARGS=(-DCMAKE_TOOLCHAIN_FILE="$(get CMAKE_TOOLCHAIN_FILE)" -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-24 -DCMAKE_BUILD_TYPE=Release)
  for k in CMAKE_MAKE_PROGRAM GLSLANGVALIDATOR ANDROID_NDK ANDROID_SDK_ROOT; do
    v="$(get $k)"; [ -n "$v" ] && ARGS+=("-D$k=$v")
  done
  echo "== Konfiguracja CMake: ${ARGS[*]}"
  cmake -S . -B build/android -G Ninja "${ARGS[@]}"
fi

~/gradle-8.9/bin/gradle -p build/android/Gothic3-apk --no-daemon --max-workers=2 "-Dorg.gradle.jvmargs=-Xmx3g -Dfile.encoding=UTF-8" assembleRelease
mkdir -p "$OUT"
cp -f build/android/Gothic3-apk/build/outputs/apk/release/Gothic3-apk-release.apk "$OUT/Gothic3.apk"
echo "== Gotowe: $OUT/Gothic3.apk"
ls -l "$OUT/Gothic3.apk"
