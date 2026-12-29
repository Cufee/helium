#!/usr/bin/env bash
# Run inside the matching helium-linux build container.
set -euo pipefail

source scripts/shared.sh
setup_environment
sccache --start-server
trap 'sccache --show-stats --stats-format=json' EXIT
mkdir -p output
fetch_sources
rm -rf build/download_cache
apply_patches
apply_domsub
helium_substitution
helium_apply_translations
helium_version
helium_resources
write_gn_args
python3 "$(dirname "$0")/configure-sccache.py" "$_src_dir"
(gn_gen)

(
  cd "$_src_dir"
  export SISO_PATH="$_src_dir/third_party/siso/cipd/siso"
  third_party/depot_tools/autoninja.py -C out/Default chrome chromedriver -j "$(nproc)" "$@"
)

version=$(python3 helium-chromium/utils/helium_version.py --tree helium-chromium --platform-tree . --print)
name="helium-$version-${ARCH}_linux"
dest="$_build_dir/$name"
mkdir -p "$dest/locales"
while read -r file; do
  # Some Chromium versions use the system XDG tools instead of bundling them.
  if [[ ( $file == xdg-mime || $file == xdg-settings ) && ! -e $_out_dir/$file ]]; then
    continue
  fi
  cp -a "$_out_dir/$file" "$dest/"
done < package/runtime-files.txt
cp "$_out_dir"/locales/*.pak "$dest/locales/"
cp package/{helium.desktop,apparmor.cfg} "$dest/"
cp package/helium-wrapper.sh "$dest/helium-wrapper"
ln -s helium "$dest/chrome"
find "$dest" -type f -exec file {} + | awk -F: '/ELF/ {print $1}' | xargs strip --strip-unneeded
"$dest/helium-wrapper" --version | grep -F "$version"
tar -C build -cf - "$name" | xz -T2 -6 > "output/$name.tar.xz"
echo 'complete=true' >> "$GITHUB_OUTPUT"
