#!/usr/bin/env bash
# Add archives to the release of a version, then offer them to installed browsers.
# Usage: GH_REPO=owner/repo UPDATE_KEY='PEM private key' publish-release.sh VERSION FILE...
set -euo pipefail

version=$1
shift
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
printf '%s\n' "$UPDATE_KEY" > "$work/key"
public=$(openssl pkey -in "$work/key" -pubout -outform DER | tail -c 32 | openssl base64 -A)
grep -qF "\"$public\"" "$(dirname "$0")/../../chromium/chrome/updater/sparkle.gni" ||
  { echo "UPDATE_KEY doesn't match the key in sparkle.gni"; exit 1; }

sign() {
  openssl pkeyutl -sign -inkey "$work/key" -rawin -in "$1" | openssl base64 -A
}

appcast() {
  cat <<XML
<?xml version="1.0" encoding="utf-8"?>
<rss version="2.0" xmlns:sparkle="http://www.andymatuschak.org/xml-namespaces/sparkle">
  <channel>
    <title>Helium Sidebar</title>
    <item>
      <title>$version</title>
      <sparkle:version>$version</sparkle:version>
      <sparkle:shortVersionString>$version</sparkle:shortVersionString>
      <sparkle:minimumSystemVersion>$1</sparkle:minimumSystemVersion>
      <enclosure url="$url" length="$size" type="application/octet-stream" sparkle:edSignature="$signature"/>
    </item>
  </channel>
</rss>
XML
}

put_feed() {
  local sha try
  for try in 1 2 3 4 5; do
    sha=$(gh api "repos/$GH_REPO/contents/$1?ref=updates" --jq .sha 2>/dev/null) || sha=
    # Another platform's job may have changed the branch in between.
    openssl base64 -A -in "$work/feeds/$1" | gh api --silent -X PUT "repos/$GH_REPO/contents/$1" \
      -f branch=updates -f message="$version" -F content=@- ${sha:+-f sha="$sha"} && return
    sleep "$try"
  done
  return 1
}

mkdir -p "$work"/feeds/{linux,mac,win} "$work/published"
published=$(gh release view "$version" --json assets --jq '.assets[] | select(.state == "uploaded").name')
new=()
args=(--prerelease=false --latest)
for file in "$@"; do
  name=$(basename "$file")
  [[ $name == *"$version"* || $name == *.AppImage ]] || { echo "$name isn't $version"; exit 1; }
  # A published archive never changes, because Nix pins its hash. Sign that one when repeating a run.
  if grep -qxF "$name" <<< "$published"; then
    gh release download "$version" --pattern "$name" --dir "$work/published"
    file=$work/published/$name
  else
    new+=("$file")
  fi
  url=https://github.com/$GH_REPO/releases/download/$version/$name
  size=$(wc -c < "$file" | tr -d ' ')
  case $name in
    *_arm64-macos.zip)
      signature=$(sign "$file")
      appcast 13.0 > "$work/feeds/mac/appcast-arm64.xml"
      ;;
    *_x64-mini-installer.exe)
      signature=$(sign "$file")
      appcast 10.0 > "$work/feeds/win/appcast.xml"
      ;;
    *-x86_64.AppImage)
      printf '%s %s' "$version" "$(openssl dgst -sha256 -r "$file" | cut -d' ' -f1)" > "$work/message"
      signature=$(sign "$work/message")
      jq -n --arg version "$version" --arg url "$url" --arg signature "$signature" '$ARGS.named' \
        > "$work/feeds/linux/appimage-x86_64.json"
      ;;
    *_linux.tar.xz)
      notes=$(gh release view "$version" --json body --jq .body)
      nix="Linux Nix fetchurl hash: \`sha256-$(openssl dgst -sha256 -binary "$file" | openssl base64 -A)\`"
      [[ $notes == *"$nix"* ]] || args+=(--notes "$notes"$'\n\n'"$nix")
      ;;
  esac
done

((${#new[@]} == 0)) || gh release upload "$version" "${new[@]}" --clobber
for feed in linux/appimage-x86_64.json mac/appcast-arm64.xml win/appcast.xml; do
  [[ ! -e $work/feeds/$feed ]] || put_feed "$feed"
done
gh release edit "$version" "${args[@]}"
