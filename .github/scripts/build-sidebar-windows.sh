#!/usr/bin/env bash
# Run from the matching helium-windows checkout, after its prepare-environment action.
set -euo pipefail

output=$PWD/output
cd /c/helium-windows # The action copies the checkout here to keep paths short.
sccache --start-server
trap 'sccache --show-stats --stats-format=json' EXIT
python -m pip install requests Pillow
# With -c, unlike a script on stdin, Windows can start the worker processes this uses.
python -c '
import build

build.prepare_source(build.parse_args())
'
rm -rf build/download_cache
mkdir build/src/out
# GitHub's C: has no space for the output, and Chromium's scripts need it on the same drive as
# Visual Studio. Mount a disk image from D: there. Siso can't start if the source is on it too.
[[ ! -d /d ]] || diskpart <<'DISK'
create vdisk file=D:\out.vhdx maximum=200000 type=expandable
attach vdisk
create partition primary
format fs=ntfs quick
assign mount=C:\helium-windows\build\src\out
DISK
python -c '
from scripts import gn

gn.write_args(arm=False, dev=False)
'
echo enable_winsparkle=true >> build/src/out/Default/args.gn
python configure-sccache.py build/src
df -h
python -c '
import sys
from scripts import gn

gn.gen()
gn.autoninja((*sys.argv[1:], *gn.RELEASE_TARGETS))
' "$@"
python package.py --output-dir "$output"
