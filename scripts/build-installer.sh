#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later

# Builds the app installer's daemon (guest/installer, arm64e, iOS SDK) into
# build/guest-installer/rootspace-installd, ad hoc signed with its entitlements. The app puts it
# into the root's /usr/libexec at every boot (GuestFiles); scripts/install-installer.sh does
# from a computer.
set -e
cd "$(dirname "$0")/.."
O=build/guest-installer
mkdir -p "$O"
xcrun -sdk iphoneos clang -arch arm64e -miphoneos-version-min=27.0 -O1 -g -Wall -fobjc-arc \
  -framework Foundation guest/installer/rootspace-installd.m -o "$O/rootspace-installd"
rm -rf "$O/rootspace-installd.dSYM"
codesign -f -s - --entitlements guest/installer/entitlements.plist "$O/rootspace-installd" 2>/dev/null
ls -l "$O/rootspace-installd"

xcrun -sdk iphoneos clang -arch arm64e -miphoneos-version-min=27.0 -O1 -Wall   guest/installer/rootspace-pkgclient.c -o "$O/rootspace-pkgclient"
codesign -f -s - "$O/rootspace-pkgclient" 2>/dev/null
ls -l "$O/rootspace-pkgclient"

# Package the Maps widget adapter with the other files staged in /usr/libexec.
xcrun -sdk iphoneos clang -arch arm64e -miphoneos-version-min=27.0 -Os -fobjc-arc -Wall \
  -dynamiclib -install_name /usr/libexec/rootspace-map-snapshot.dylib -framework Foundation \
  guest/maps/MapSnapshot.m -o "$O/rootspace-map-snapshot.dylib"
codesign -f -s - "$O/rootspace-map-snapshot.dylib"

# The AirDrop window's adapter, which hands what is shared to Android's Quick Share.
xcrun -sdk iphoneos clang -arch arm64e -miphoneos-version-min=27.0 -Os -fobjc-arc -Wall \
  -dynamiclib -install_name /usr/libexec/rootspace-airdrop.dylib -framework Foundation -framework UIKit \
  -framework CoreGraphics -framework UniformTypeIdentifiers guest/airdrop/AirDrop.m -o "$O/rootspace-airdrop.dylib"
codesign -f -s - "$O/rootspace-airdrop.dylib"

app="$O/share/Payload/Install.app"
ext="$app/PlugIns/Share.appex"
mkdir -p "$ext"
cp guest/share/Info.plist "$app/"
icon="$O/AppIcon.icon"
mkdir -p "$icon/Assets"
cp guest/share/icon.json "$icon/"
sed -e '/^<rect /d' -e 's/viewBox="0 0 108 108"/viewBox="0 0 108 108" width="1024" height="1024"/' \
  assets/rootspace-logo.svg > "$O/Logo.svg"
sed '/#F5F5F7/d' "$O/Logo.svg" > "$icon/Assets/Robot.svg"
sed '/#3DDC84/d' "$O/Logo.svg" > "$icon/Assets/Details.svg"
xcrun actool "$icon" --compile "$app" --platform iphoneos --minimum-deployment-target 26.0 \
  --target-device iphone --target-device ipad --app-icon AppIcon \
  --output-partial-info-plist "$O/icons.plist"
/usr/libexec/PlistBuddy -c "Merge $O/icons.plist" "$app/Info.plist"
cp guest/share/Extension.plist "$ext/Info.plist"
build_share() {
  xcrun -sdk iphoneos clang -arch arm64 -miphoneos-version-min=16.0 -O1 -Wall -fobjc-arc \
    -framework Foundation -framework UIKit -framework UniformTypeIdentifiers -framework ImageIO \
    -framework CoreGraphics -framework QuartzCore -larchive guest/share/main.m guest/share/Preview.m "$@"
}
build_share -DSHARE_EXTENSION -fapplication-extension -e _NSExtensionMain -o "$ext/Share"
codesign -f -s - "$ext"
folder="$app/PlugIns/Folder.appex"
mkdir -p "$folder"
cp guest/share/Folder.plist "$folder/Info.plist"
xcrun -sdk iphoneos clang -arch arm64 -miphoneos-version-min=16.0 -O1 -Wall -fobjc-arc \
  -fapplication-extension -e _NSExtensionMain -framework Foundation -framework FileProvider \
  -framework UniformTypeIdentifiers guest/share/Folder.m guest/share/FolderLink.m -o "$folder/Folder"
codesign -f -s - --entitlements guest/share/Folder.entitlements "$folder"
build_share guest/clipboard/main.m -framework FileProvider -o "$app/Install"
codesign -f -s - --entitlements guest/share/Folder.entitlements "$app"

# Phone motion adapter for Compass and Measure.
xcrun -sdk iphoneos clang -arch arm64e -miphoneos-version-min=17.0 -Os -fobjc-arc -Wall -Werror \
  -dynamiclib -install_name /usr/libexec/rootspace-sensors.dylib -framework Foundation -framework CoreLocation \
  -framework UIKit -framework CoreMotion guest/panel/Motion.m -o "$O/rootspace-sensors.dylib"
codesign -f -s - "$O/rootspace-sensors.dylib"

xcrun -sdk iphoneos clang -arch arm64e -miphoneos-version-min=16.0 -Os -Wall \
  -dynamiclib -install_name /usr/libexec/rootspace-status-bar.dylib -framework Foundation \
  guest/panel/StatusBar.m guest/panel/HomeLayout.m guest/panel/IconEditing.m -o "$O/rootspace-status-bar.dylib"
codesign -f -s - "$O/rootspace-status-bar.dylib"

# User-session input source for the Mac key bar.
xcrun -sdk macosx clang -arch arm64 -mmacosx-version-min=14.0 -Os -Wall \
  -framework Carbon -framework CoreFoundation -framework ApplicationServices -framework CoreGraphics \
  guest/panel/mac-input.c -o "$O/rootspace-mac-input"
codesign -f -s - "$O/rootspace-mac-input"

# Stage both stopwatch libraries with the other app adapters for the APK job.
scripts/build-stopwatch.sh
