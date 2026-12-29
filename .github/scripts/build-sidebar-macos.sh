#!/usr/bin/env bash
# Run from the matching helium-macos checkout, after its prepare-environment action.
set -euo pipefail

arch=$1
source devutils/shared.sh
sccache --start-server
trap 'sccache --show-stats --stats-format=json' EXIT
mkdir -p output
prepare_sources
rm -rf build/download_cache
write_gn_args "$arch" ci
printf '%s\n' 'cc_wrapper="sccache"' enable_sparkle=true >> "$_out_dir/args.gn"
python3 "$(dirname "$0")/configure-sccache.py" "$_src_dir"
(gn_gen)
(helium_build)

app="$_out_dir/Helium.app"
xattr -cr "$app"
codesign --force --deep --sign - "$app"
codesign --verify --deep --strict "$app"
lipo "$app/Contents/MacOS/Helium" -verify_arch "$arch"
version=$(python3 helium-chromium/utils/helium_version.py --tree helium-chromium --platform-tree . --print)
ditto -c -k --keepParent "$app" "output/helium_${version}_$arch-macos.zip"
