#!/usr/bin/env bash
# Run from the matching helium-macos checkout, after its prepare-environment action.
set -euo pipefail

arch=$1
source devutils/shared.sh
sccache --start-server
trap 'sccache --show-stats --stats-format=json' EXIT
mkdir -p output
if [[ -f checkpoint/src.tar.zst ]]; then
  mkdir -p build
  zstd -dc checkpoint/src.tar.zst | tar -xf - -C build
  rm checkpoint/src.tar.zst
else
  prepare_sources
  rm -rf build/download_cache
  write_gn_args "$arch" ci
  echo 'cc_wrapper="sccache"' >> "$_out_dir/args.gn"
  python3 "$(dirname "$0")/configure-sccache.py" "$_src_dir"
  (gn_gen)
fi

# Upstream's CI build stops in time to save a checkpoint and logs a finished build.
./github_build.sh "$arch"
if [[ ! -f build_finished_$arch.log ]]; then
  tar -cf - -C build src | zstd -3 -T0 -o output/src.tar.zst
  echo 'complete=false' >> "$GITHUB_OUTPUT"
  exit 0
fi

app="$_out_dir/Helium.app"
xattr -cr "$app"
codesign --force --deep --sign - "$app"
codesign --verify --deep --strict "$app"
lipo "$app/Contents/MacOS/Helium" -verify_arch "$arch"
version=$(python3 helium-chromium/utils/helium_version.py --tree helium-chromium --platform-tree . --print)
ditto -c -k --keepParent "$app" "output/helium_${version}_$arch-macos.zip"
echo 'complete=true' >> "$GITHUB_OUTPUT"
