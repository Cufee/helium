#!/usr/bin/env bash
# Run on a fresh runner, without executing anything from the build artifacts.
set -euo pipefail

version=$1
tag=$2
[[ $version =~ ^[0-9]+\.[0-9]+\.[0-9]+\.[0-9]+$ ]]
[[ $tag =~ ^sidebar-[0-9.]+-[0-9a-f]+$ ]]
public_key=$(cat .github/sparkle.pub)
swift -e 'import CryptoKit; import Foundation
let seed = Data(base64Encoded: ProcessInfo.processInfo.environment["SPARKLE_PRIVATE_KEY"]!)!
let key = try Curve25519.Signing.PrivateKey(rawRepresentation: seed)
guard key.publicKey.rawRepresentation.base64EncodedString() == CommandLine.arguments[1] else { exit(1) }' "$public_key"

sign() {
  printf '%s\n' "$SPARKLE_PRIVATE_KEY" | sign_update --ed-key-file - "$@"
}

for arch in arm64 x86_64; do
  file="Helium-Sidebar-$arch.zip"
  feed="assets/appcast-$arch.xml"
  plist=$(unzip -p "assets/$file" 'Helium Sidebar.app/Contents/Info.plist' | plutil -convert xml1 -o - -)
  value() { plutil -extract "$1" raw -o - - <<< "$plist"; }
  [[ $(value CFBundleIdentifier) == com.cufee.helium.sidebar ]]
  [[ $(value CFBundleVersion) == "$version" ]]
  [[ $(value SUPublicEDKey) == "$public_key" ]]
  [[ $(value SUEnableAutomaticChecks) == true && $(value SUAutomaticallyUpdate) == true ]]
  [[ $(value SUVerifyUpdateBeforeExtraction) == true && $(value SURequireSignedFeed) == true ]]
  minimum=$(value LSMinimumSystemVersion)
  [[ $minimum =~ ^[0-9.]+$ ]]
  signature=$(sign -p "assets/$file")
  sign --verify "assets/$file" "$signature"
  cat > "$feed" <<EOF
<?xml version="1.0" encoding="utf-8"?>
<rss version="2.0" xmlns:sparkle="http://www.andymatuschak.org/xml-namespaces/sparkle">
  <channel>
    <title>Helium Sidebar for macOS ($arch)</title>
    <item>
      <title>Helium Sidebar $version</title>
      <sparkle:version>$version</sparkle:version>
      <sparkle:shortVersionString>$version</sparkle:shortVersionString>
      <sparkle:minimumSystemVersion>$minimum</sparkle:minimumSystemVersion>
      <enclosure url="https://github.com/Cufee/helium/releases/download/$tag/$file"
        length="$(stat -f %z "assets/$file")" type="application/octet-stream"
        sparkle:edSignature="$signature"/>
    </item>
  </channel>
</rss>
EOF
  sign -p "$feed"
  sign --verify "$feed"
done
