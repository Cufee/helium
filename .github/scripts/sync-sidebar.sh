#!/usr/bin/env bash
# Merge a Helium release in a detached checkout. Only the caller can publish it.
set -euo pipefail

release=$(git rev-parse --verify "$1^{commit}")
if git merge-base --is-ancestor "$release" HEAD; then
  echo 'Helium release already applied.'
  exit 0
fi
if git symbolic-ref -q HEAD || ! git diff --quiet HEAD; then
  echo 'Run in a clean, detached checkout.' >&2
  exit 1
fi

work=$(mktemp -d)
trap 'if git rev-parse -q --verify MERGE_HEAD >/dev/null; then git merge --abort; fi; rm -rf "$work"' EXIT
base=$(git merge-base HEAD "$release")
git show "$base:patches/series" > "$work/upstream"
lines=$(wc -l < "$work/upstream")
head -n "$lines" patches/series | cmp - "$work/upstream"
tail -n "+$((lines + 1))" patches/series > "$work/sidebar"
grep -Fxq helium/ui/layout/sidebar-pins.patch "$work/sidebar"
grep -Fxq '<!-- Upstream Helium README -->' README.md
sed '/^<!-- Upstream Helium README -->$/q' README.md > "$work/header"

git merge --no-ff --no-commit "$release" || git rev-parse --verify MERGE_HEAD
# A release must not replace the workflows that control signing and publishing.
git restore --source=HEAD --staged --worktree -- .github/workflows
git restore --source="$release" --staged --worktree -- README.md patches/series i18n/source.gen.json
if [[ -n $(git ls-files -u) ]]; then
  git diff --name-only --diff-filter=U >&2
  exit 1
fi
cat "$work/header" > README.md
git show "$release:README.md" >> README.md
last=$(awk 'NF && $1 !~ /^#/ {last=$1} END {print last}' patches/series)
cat "$work/sidebar" >> patches/series

src=${2:-$work/src}
if [[ ! -d $src ]]; then
  mkdir -p "$work/cache" "$src"
  python3 utils/downloads.py retrieve -i downloads.ini deps.ini -c "$work/cache" --hide-progress-bar
  python3 utils/downloads.py unpack -i downloads.ini deps.ini -c "$work/cache" "$src"
fi

source devutils/set_quilt_vars.sh
(
  cd "$src"
  quilt --quiltrc - push --fuzz 0 "$last"
  quilt --quiltrc - push --fuzz 0 --refresh -a
  quilt --quiltrc - pop -a
)
while read -r patch; do
  # Refuse any change to the edit or its context, even after a successful push.
  git show "HEAD:patches/$patch" | sed '/^@@ /d' > "$work/before"
  sed '/^@@ /d' "patches/$patch" | cmp - "$work/before"
  git add "patches/$patch"
done < "$work/sidebar"

python3 devutils/i18n.py generate
python3 devutils/i18n_lint.py
python3 devutils/lint.py
python3 devutils/validate_config.py
python3 devutils/validate_patches.py -l "$src" -v
git add README.md patches/series i18n/source.gen.json
git commit -m "merge: update sidebar to Helium $(python3 utils/helium_version.py --tree . --print)"
