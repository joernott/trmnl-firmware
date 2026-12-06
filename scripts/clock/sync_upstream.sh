#!/usr/bin/env bash
# Brings the clock firmware up to date with the upstream TRMNL firmware.
#
#   main   mirrors usetrmnl/firmware: fast-forwarded only, never committed to
#   clock  the clock firmware: upstream merged in, the clock changes on top
#
# Usage: scripts/clock/sync_upstream.sh [upstream ref, default upstream/main, e.g. v1.8.21]
# Run it from a clean working tree. It stops on a conflict it can't resolve, for you to finish the merge.

set -euo pipefail
cd "$(dirname "$0")/../.."

REF="${1:-upstream/main}"

if ! git remote get-url upstream > /dev/null 2>&1; then
  git remote add upstream https://github.com/usetrmnl/firmware.git
fi
if [ -n "$(git status --porcelain --untracked-files=no)" ]; then
  echo "The working tree has changes: commit or stash them first." >&2
  exit 1
fi

git fetch upstream --tags
git switch main
git merge --ff-only upstream/main
git switch clock
BEFORE=$(git rev-parse HEAD)

if git merge --no-edit -m "Merge upstream $REF into clock" "$REF"; then
  echo "Merged $REF without conflicts."
else
  # The portal page is generated from portal/index.html: take the merged HTML and build the header again
  if git diff --name-only --diff-filter=U | grep -qx "lib/wificaptive/src/WifiCaptivePage.h"; then
    git checkout --theirs lib/wificaptive/src/WifiCaptivePage.h
    if ! git diff --name-only --diff-filter=U | grep -qx "lib/wificaptive/portal/index.html"; then
      python lib/wificaptive/portal/convert.py
      git add lib/wificaptive/src/WifiCaptivePage.h
    fi
  fi
  if [ -n "$(git diff --name-only --diff-filter=U)" ]; then
    echo "Resolve these conflicts, then run: python lib/wificaptive/portal/convert.py (if index.html changed)," >&2
    echo "git add the files and git commit:" >&2
    git diff --name-only --diff-filter=U >&2
    exit 1
  fi
  git commit --no-edit
  echo "Merged $REF; the portal page was generated again."
fi

# The clock's ESP-IDF configuration is a copy of the TRMNL X's: copy it again when upstream changed that
if ! git diff --quiet "$BEFORE" HEAD -- sdkconfigs/sdkconfig.TRMNL_X; then
  cp sdkconfigs/sdkconfig.TRMNL_X sdkconfigs/sdkconfig.TRMNL_X_CLOCK
  git add sdkconfigs/sdkconfig.TRMNL_X_CLOCK
  git commit -m "Copy the TRMNL X's ESP-IDF configuration to the clock's"
  echo "Upstream changed sdkconfig.TRMNL_X: copied it to sdkconfig.TRMNL_X_CLOCK."
fi

echo "Next: pio run -e TRMNL_X_CLOCK && pio test -e native, then git push origin main clock"
