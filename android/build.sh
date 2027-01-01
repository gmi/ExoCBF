#!/usr/bin/env bash
# Builds the installer app for Android with Google's tools, without Gradle.   ./build.sh VERSION NUMBER -> build/ExoCBF-android.apk
# Needs mod/build-android/libexocbf.so. KEYSTORE, KEYPASS: the key that signs the app; updates only install over each other with the same key.
set -euo pipefail; cd "$(dirname "$0")"; V="${1:?version}" N="${2:?number}"; SDK="${ANDROID_HOME:-$HOME/Android/Sdk}"; BT=$(ls -d "$SDK"/build-tools/* | tail -1); PF=$(ls -d "$SDK"/platforms/* | tail -1)/android.jar
: "${KEYSTORE:?path of the signing key}" "${KEYPASS:?its password}"; A=8.13.2; J=lib/apksig-$A.jar; B=build; mkdir -p lib; rm -rf "${B:?}"; mkdir -p $B/{gen/exocbf/installer,cls,dex,assets}
[ -f $J ] || curl -sfo $J https://dl.google.com/dl/android/maven2/com/android/tools/build/apksig/$A/apksig-$A.jar; echo "c070ed1394629d74641aa0906f60b2ffa1ee77e6366a1f93437f59717b1aeb89  $J" | sha256sum -c --quiet
[[ "${CBF_UPDATE_REPO:-}" =~ ^([A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+)?$ ]] || { echo "bad CBF_UPDATE_REPO"; exit 1; }; R="${CBF_UPDATE_REPO:+https://github.com/$CBF_UPDATE_REPO/releases}"
echo "package exocbf.installer; final class BuildId { static final int N = $N; static final String V = \"$V\", RELEASES = \"${TEST_RELEASES:-$R}\"; }" > $B/gen/exocbf/installer/BuildId.java; cp ../mod/build-android/libexocbf.so $B/assets/
"$BT/aapt2" compile --dir res -o $B/res.zip; "$BT/aapt2" link -o $B/a.apk -I "$PF" --manifest "${MANIFEST:-AndroidManifest.xml}" --min-sdk-version 28 --target-sdk-version 35 --version-code "$N" --version-name "$V" -A $B/assets $B/res.zip
javac -nowarn -Xlint:-options -source 17 -target 17 -d $B/cls -cp "$J:$PF" $(find src $B/gen -name '*.java') 2>&1 | grep -vE "^Note|^warning|^[0-9]+ warning" || true
"$BT/d8" --release --min-api 28 --lib "$PF" --output $B/dex $(find $B/cls -name '*.class') $J; (cd $B/dex && zip -q ../a.apk classes*.dex)
"$BT/zipalign" -f 4 $B/a.apk $B/b.apk; "$BT/apksigner" sign --ks "$KEYSTORE" --ks-pass env:KEYPASS --out $B/ExoCBF-android.apk $B/b.apk; "$BT/apksigner" verify --print-certs $B/ExoCBF-android.apk | head -2; rm -f $B/a.apk $B/b.apk $B/*.idsig; ls -la $B/ExoCBF-android.apk
