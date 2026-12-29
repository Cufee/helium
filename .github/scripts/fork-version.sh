#!/usr/bin/env bash
# Print the version of the checked-out fork: Helium's version, then the number of commits up to the
# last one that changes the browser. It always grows, so every release updates the one before.
set -euo pipefail

commit=$(git log -1 --first-parent --format=%H -- . ':(exclude)README.md' ':(exclude)docs/**' ':(exclude).github/workflows/**')
version=$(python3 utils/helium_version.py --tree . --print)
count=$(git rev-list --count "$commit")
echo "$version.$count"
