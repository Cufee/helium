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
next=$(jq -n --arg tag "$tag" --arg sha "$sha" '{helium: {tag: $tag, commit: $sha}}')
for repo in helium-linux helium-macos helium-windows; do
  release=$(gh api "repos/imputnet/$repo/releases/latest" --jq 'select(.draft == false and .prerelease == false) | .tag_name')
  [[ $release =~ ^[0-9]+\.[0-9]+\.[0-9]+\.[0-9]+$ ]]
  commit=$(gh api "repos/imputnet/$repo/commits/refs/tags/$release" --jq .sha)
  [[ $commit =~ ^[0-9a-f]{40}$ ]]
  base=$(gh api "repos/imputnet/$repo/contents/helium-chromium?ref=$commit" --jq .sha)
  if [[ ${release%.*} != "$tag" || $base != "$sha" ]]; then
    echo "Waiting for $repo to package Helium $tag at $sha."
    exit 0
  fi
  next=$(jq --arg repo "$repo" --arg tag "$release" --arg commit "$commit" \
    '.[$repo] = {tag: $tag, commit: $commit}' <<< "$next")
done

git fetch --no-tags https://github.com/imputnet/helium.git "refs/tags/$tag"
[[ $(git rev-parse 'FETCH_HEAD^{commit}') == "$sha" ]]
echo "$next" > "$RUNNER_TEMP/helium.lock.json"
echo 'sync=true' >> "$GITHUB_OUTPUT"
