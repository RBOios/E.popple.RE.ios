#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
out="$PWD/build"
derived="$out/DerivedData"
app="$derived/Build/Products/Release-iphoneos/EPPort.app"
stage="$out/package"
mkdir -p "$out"
xcrun --sdk macosx swiftc -swift-version 5 -parse-as-library \
  App/SessionLog.swift Tests/SessionLogTest.swift -o "$out/test-session-log"
"$out/test-session-log"
xcrun --sdk macosx swiftc -swift-version 5 -parse-as-library App/TouchRun.swift App/ActionDiamond.swift Tests/TouchRunTest.swift -o "$out/test-touch-run"
"$out/test-touch-run"
rm -rf "$stage" "$app"
rm -f "$out/EPPort-unsigned.ipa" "$out/EPPort-resign.ipa"
xcodebuild -project EPPort.xcodeproj -scheme EPPort \
  -configuration Release -sdk iphoneos -destination 'generic/platform=iOS' \
  -derivedDataPath "$derived" CODE_SIGNING_ALLOWED=NO CODE_SIGNING_REQUIRED=NO \
  CODE_SIGN_IDENTITY="" DEVELOPMENT_TEAM="" ARCHS=arm64 ONLY_ACTIVE_ARCH=NO \
  CURRENT_PROJECT_VERSION="${GITHUB_RUN_NUMBER:-1}" build
test -x "$app/EPPort"
xcrun lipo "$app/EPPort" -verify_arch arm64
plutil -lint "$app/Info.plist"
mkdir -p "$stage/Payload"
ditto "$app" "$stage/Payload/EPPort.app"
(cd "$stage" && /usr/bin/zip -q -r -y "$out/EPPort-unsigned.ipa" Payload)
python3 Tools/check-ipa.py "$out/EPPort-unsigned.ipa"
