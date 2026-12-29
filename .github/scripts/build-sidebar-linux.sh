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

app="$_build_dir/Helium.AppDir"
icons="$app/usr/share/icons/hicolor/256x256/apps"
rm -rf "$app"
mkdir -p "$app/opt" "$icons"
mv "$dest" "$app/opt/helium"
cp "$app/opt/helium/helium.desktop" "$app/"
cp "$app/opt/helium/product_logo_256.png" "$app/helium.png"
cp "$app/helium.png" "$icons/"
install -m 755 package/helium-wrapper-appimage.sh "$app/AppRun"
tools=https://github.com/AppImage
curl -fL --retry 3 --output-dir build -O "$tools/appimagetool/releases/download/1.9.1/appimagetool-x86_64.AppImage" \
  -O "$tools/type2-runtime/releases/download/20251108/runtime-x86_64"
(cd build && sha256sum -c <<'SUMS')
ed4ce84f0d9caff66f50bcca6ff6f35aae54ce8135408b3fa33abfc3cb384eb0  appimagetool-x86_64.AppImage
2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d  runtime-x86_64
SUMS
chmod +x build/appimagetool-x86_64.AppImage
# Updates replace the file in place, so its name has no version.
ARCH=$ARCH APPIMAGE_EXTRACT_AND_RUN=1 build/appimagetool-x86_64.AppImage \
  --runtime-file build/runtime-x86_64 "$app" "output/helium-$ARCH.AppImage"
