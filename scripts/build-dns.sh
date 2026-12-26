#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later

set -eu
cd "$(dirname "$0")/.."
O=build/guest-dns
mkdir -p "$O"
# Keep the packageable outputs intact until both daemons have their entitlements.
T=$(mktemp -d "$O/.build.XXXXXX")
trap 'rm -rf "$T"' EXIT
xcrun -sdk iphoneos clang -arch arm64e -miphoneos-version-min=27.0 -O1 -Wall -fblocks \
  -framework CoreFoundation -framework SystemConfiguration \
  guest/dns/rootspace-dns.c -o "$T/rootspace-dns"
# Its entitlement lets it publish en0's service to configd as mobile (guest/dns/rootspace-dns.c).
codesign -f -s - --entitlements guest/dns/rootspace-dns.entitlements "$T/rootspace-dns"

xcrun -sdk macosx clang -arch arm64e -mmacosx-version-min=27.0 -O1 -Wall -fblocks \
  -framework CoreFoundation -framework SystemConfiguration \
  guest/dns/rootspace-dns.c -o "$T/rootspace-dns-mac"
codesign -f -s - --entitlements guest/dns/rootspace-dns.entitlements "$T/rootspace-dns-mac"

mv -f "$T/rootspace-dns" "$O/rootspace-dns"
mv -f "$T/rootspace-dns-mac" "$O/rootspace-dns-mac"
