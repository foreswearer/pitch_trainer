#!/usr/bin/env bash
# Builds build/pitch-trainer.apk. Needs blood, a JDK 17+, and ANDROID_HOME with an NDK, build tools and platform 35+.
# Signs with $KEYSTORE / $KEYSTORE_PASSWORD when set, otherwise with a debug key made on first use.
set -euo pipefail
cd "$(dirname "$0")/.."
: "${ANDROID_HOME:?set ANDROID_HOME to the Android SDK}"
code=${VERSION_CODE:-1}
name=$(sed -n 's/.*version: "\(.*\)".*/\1/p' desktop/package.blood)
tools=$(ls -d "$ANDROID_HOME"/build-tools/3[5-9].* | sort -V | tail -1)
platform=$(ls -d "$ANDROID_HOME"/platforms/android-3[5-9]* | sort -V | tail -1)/android.jar

./scripts/vendor.sh
out=build/android
rm -rf $out
mkdir -p $out/{gen,classes,apk/lib/arm64-v8a}

blood build pitch.android --emit cdylib --target android-arm64 -o $out/apk/lib/arm64-v8a/libpitch.so

"$tools/aapt2" compile --dir android/res -o $out/res.zip
"$tools/aapt2" link $out/res.zip -I "$platform" --manifest android/AndroidManifest.xml --java $out/gen \
    --min-sdk-version 28 --target-sdk-version 35 --version-code "$code" --version-name "$name" -o $out/base.apk

find android/java android/vendor/android/java $out/gen -name '*.java' > $out/sources
javac -nowarn -source 17 -target 17 -classpath "$platform" -d $out/classes @$out/sources
find $out/classes -name '*.class' > $out/class-list
"$tools/d8" --release --min-api 28 --lib "$platform" --output $out/apk @$out/class-list

# Native code stays uncompressed and page aligned: Android maps it straight from the APK.
(cd $out/apk && zip -q -0 -r ../base.apk lib classes.dex)
"$tools/zipalign" -f -P 16 4 $out/base.apk $out/aligned.apk

key=${KEYSTORE:-build/debug.keystore}
pass=${KEYSTORE_PASSWORD:-android}
if [ -z "${KEYSTORE:-}" ] && [ ! -f "$key" ]; then
    keytool -genkeypair -keystore "$key" -storepass "$pass" -alias app -keyalg RSA -validity 10000 -dname "CN=Pitch Trainer debug"
fi
"$tools/apksigner" sign --ks "$key" --ks-pass "pass:$pass" --out build/pitch-trainer.apk $out/aligned.apk
"$tools/apksigner" verify build/pitch-trainer.apk
ls -l build/pitch-trainer.apk
