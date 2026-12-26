#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later

# Builds the daemon that shows the phone's SIM cards in the status bar (guest/cellular, arm64e,
# iOS SDK) into build/guest-cellular/rootspace-cellular, ad hoc signed with its entitlements. The
# app puts it into the root's /usr/libexec while its setting is on (GuestFiles) and fwprep
# registers its job. It is put in its place only once it is signed.
set -eu
cd "$(dirname "$0")/.."
O=build/guest-cellular
mkdir -p "$O"
T="$O/rootspace-cellular.new"
rm -f "$T"
trap 'rm -f "$T"' EXIT
xcrun -sdk iphoneos clang -arch arm64e -miphoneos-version-min=27.0 -O1 -Wall -fobjc-arc \
  -framework Foundation guest/cellular/rootspace-cellular.m -o "$T"
codesign -f -s - --entitlements guest/cellular/entitlements.plist "$T"
mv "$T" "$O/rootspace-cellular"
ls -l "$O/rootspace-cellular"
