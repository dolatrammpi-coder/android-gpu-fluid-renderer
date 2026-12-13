#!/usr/bin/env bash
set -euo pipefail
# Requires ANDROID_SDK_ROOT with Android API 35, NDK 26.3.11579264, CMake 3.22.1, JDK 17
if [ ! -f "./gradlew" ]; then
  gradle wrapper --gradle-version 8.7
fi
./gradlew assembleDebug
echo "APK ready at: app/build/outputs/apk/debug/app-debug.apk"
