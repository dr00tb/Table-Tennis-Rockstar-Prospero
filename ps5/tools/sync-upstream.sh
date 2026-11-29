#!/usr/bin/env bash
# Bring the fork up to date with the Windows project it is forked from.
#
#   ps5/tools/sync-upstream.sh            fetch, update main, merge into this branch
#   ps5/tools/sync-upstream.sh --check    only show what upstream has that we don't
#
# Layout: `main` mirrors upstream's main and is never committed to; the PS5
# work lives on `prospero`, entirely under ps5/, so the merge itself does not
# conflict. What a merge can still break is listed at the end: the console
# host has to follow some upstream files by hand.
set -euo pipefail

UPSTREAM_URL=https://github.com/davidptrssvea/Table-Tennis-Rockstar-PC.git
cd "$(git rev-parse --show-toplevel)"

git remote get-url upstream >/dev/null 2>&1 || git remote add upstream "$UPSTREAM_URL"
# The root README is the fork's own (.gitattributes: merge=ours); this makes
# that attribute work, so upstream's README changes never conflict with it.
git config merge.ours.driver true
git fetch --tags upstream

branch=$(git symbolic-ref --short HEAD)
base=$(git merge-base HEAD upstream/main)
if [ "$base" = "$(git rev-parse upstream/main)" ]; then
  echo "Already up to date with upstream/main ($(git describe --tags --always upstream/main))."
  exit 0
fi

echo "Upstream commits not in $branch:"
git log --oneline "$base..upstream/main"
echo
# Files the PS5 build depends on without containing them.
watched=(
  project/tools/native_edits.json   # edits may call host functions ps5/src must define
  project/tools/patch_native.py
  project/engine.json               # SDK version: ps5/sdk-patches apply to one commit
  project/sdk-patches
  project/sdk-overrides
  project/tabletennis_manifest.toml
  project/overrides.toml
  project/src/intro_skip.cpp        # ported by hand into ps5/src/game_hooks.cpp
  project/src/intro_skip.h
  project/src/frame_pacer.h
  project/src/pc_features.h
  project/src/system_link.h
)
paths=()
for entry in "${watched[@]}"; do paths+=("$entry"); done
changed=$(git diff --stat "$base" upstream/main -- "${paths[@]}")

if [ "${1:-}" = "--check" ]; then
  [ -n "$changed" ] && { echo "Changes the PS5 build has to follow:"; echo "$changed"; }
  exit 0
fi

if [ -n "$(git status --porcelain --untracked-files=no)" ]; then
  echo "Commit or stash your changes first." >&2
  exit 1
fi
if [ "$branch" = main ]; then
  git merge --ff-only upstream/main
else
  git branch -f main upstream/main
  git merge --no-edit upstream/main
fi

echo
if ! git diff --quiet "$base" upstream/main -- README.md; then
  echo "Upstream's README changed (ours is kept). To read what is new there:"
  echo "  git diff $(git rev-parse --short "$base") upstream/main -- README.md"
  echo
fi
if [ -n "$changed" ]; then
  echo "Merged. These changed upstream and the PS5 build depends on them:"
  echo "$changed"
  echo
  echo "Regenerate and rebuild (ps5/build.sh); a link error naming a Tabletennis_*"
  echo "or tabletennis:: symbol means ps5/src needs the new host function."
else
  echo "Merged. Nothing the PS5 build depends on changed; rebuild with ps5/build.sh."
fi
