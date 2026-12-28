#!/usr/bin/env bash
set -euo pipefail

lock=.github/helium.lock.json
current=$(jq -er '.helium.tag' "$lock")
tag=$(gh api repos/imputnet/helium/releases/latest --jq 'select(.draft == false and .prerelease == false) | .tag_name')
[[ $tag =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]]
if ! jq -en --arg old "$current" --arg new "$tag" \
  'def version: split(".") | map(tonumber); ($new | version) > ($old | version)' >/dev/null; then
  echo "Keeping pinned Helium $current."
  exit 0
fi

sha=$(gh api "repos/imputnet/helium/commits/refs/tags/$tag" --jq .sha)
[[ $sha =~ ^[0-9a-f]{40}$ ]]
linux=$(gh api repos/imputnet/helium-linux/releases/latest --jq 'select(.draft == false and .prerelease == false) | .tag_name')
[[ $linux =~ ^[0-9]+\.[0-9]+\.[0-9]+\.[0-9]+$ ]]
commit=$(gh api "repos/imputnet/helium-linux/commits/refs/tags/$linux" --jq .sha)
[[ $commit =~ ^[0-9a-f]{40}$ ]]
base=$(gh api "repos/imputnet/helium-linux/contents/helium-chromium?ref=$commit" --jq .sha)
if [[ ${linux%.*} != "$tag" || $base != "$sha" ]]; then
  echo "Waiting for helium-linux to package Helium $tag at $sha."
  exit 0
fi

git fetch --no-tags https://github.com/imputnet/helium.git "refs/tags/$tag"
[[ $(git rev-parse 'FETCH_HEAD^{commit}') == "$sha" ]]
jq -n --arg tag "$tag" --arg sha "$sha" --arg linux "$linux" --arg commit "$commit" \
  '{helium: {tag: $tag, commit: $sha}, "helium-linux": {tag: $linux, commit: $commit}}' > "$RUNNER_TEMP/helium.lock.json"
echo 'sync=true' >> "$GITHUB_OUTPUT"
