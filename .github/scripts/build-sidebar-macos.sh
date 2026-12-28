#!/usr/bin/env bash
# Run from the matching helium-macos checkout on a hosted macOS runner.
set -euo pipefail

arch=$1
source devutils/shared.sh
mkdir -p output
if [[ -f checkpoint/src.tar.zst ]]; then
  mkdir -p build
  zstd -dc checkpoint/src.tar.zst | tar -xf - -C build
  rm checkpoint/src.tar.zst
else
  # The fourth component must advance even for sidebar-only releases.
  echo "$GITHUB_RUN_NUMBER" > revision.txt
  prepare_sources
  rm -rf build/download_cache
  write_gn_args "$arch" dev
  args="$_out_dir/args.gn"
  sed -i '' -e 's/^symbol_level=.*/symbol_level=0/' \
    -e 's/^is_component_build=true/is_component_build=false/' "$args"
  printf 'enable_sparkle=true\nsparkle_ed_key="%s"\n' "$(cat helium-chromium/.github/sparkle.pub)" >> "$args"
  (gn_gen)
fi

# Reserve the last hour of the runner's six hours for a resumable checkpoint.
remaining=$((5 * 3600 + $(cat epoch_job_start.txt) - $(date +%s)))
(( remaining > 0 ))
status=0
timeout -k 5m -s INT "${remaining}s" ./devutils/shared.sh build -j 4 || status=$?
if [[ $status == 124 ]]; then
  tar -cf - -C build src | zstd -3 -T0 -o output/src.tar.zst
  echo 'complete=false' >> "$GITHUB_OUTPUT"
  exit 0
fi
if [[ $status != 0 ]]; then
  exit "$status"
fi

app="$_out_dir/Helium Sidebar.app"
mv "$_out_dir/Helium.app" "$app"
xattr -cr "$app"
codesign --force --deep --sign - "$app"
codesign --verify --deep --strict "$app"
lipo -verify_arch "$arch" "$app/Contents/MacOS/Helium"
ditto -c -k --keepParent "$app" "output/Helium-Sidebar-$arch.zip"
echo 'complete=true' >> "$GITHUB_OUTPUT"
