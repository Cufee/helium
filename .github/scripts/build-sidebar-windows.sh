#!/usr/bin/env bash
# Run from the matching helium-windows checkout, after its prepare-environment action.
set -euo pipefail

output=$PWD/output
mkdir /c/hw
# The build needs more space than GitHub's C: has. Chromium's scripts fail when the source is on
# another drive than Visual Studio, so keep a disk image on D: and mount it on C:.
[[ ! -d /d ]] || diskpart <<'DISK'
create vdisk file=D:\hw.vhdx maximum=200000 type=expandable
attach vdisk
create partition primary
format fs=ntfs quick
assign mount=C:\hw
DISK
cp -r . /c/hw
cd /c/hw
sccache --start-server
trap 'sccache --show-stats --stats-format=json' EXIT
python -m pip install requests Pillow
# With -c, unlike a script on stdin, Windows can start the worker processes this uses.
python -c '
import build
from scripts import gn

build.prepare_source(build.parse_args())
gn.write_args(arm=False, dev=False)
'
rm -rf build/download_cache
echo enable_winsparkle=true >> build/src/out/Default/args.gn
python configure-sccache.py build/src
python -c '
import sys
from scripts import gn

gn.gen()
gn.autoninja((*sys.argv[1:], *gn.RELEASE_TARGETS))
' "$@"
python package.py --output-dir "$output"
