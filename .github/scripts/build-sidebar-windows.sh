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
from scripts import gn

build.prepare_source(build.parse_args())
gn.write_args(arm=False, dev=False)
'
rm -rf build/download_cache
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
