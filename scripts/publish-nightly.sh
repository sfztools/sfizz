#!/bin/bash
# Publish a nightly build as a prerelease, and delete the previous one.
# The releases of this repository are immutable: neither their files nor their
# tag can change, and the name of a tag can't be used again, even after deleting
# it. Hence each nightly build has a release and a tag of its own.
#
# Usage: publish-nightly.sh <file>...
# It uses the GitHub CLI, with GITHUB_REPOSITORY, GITHUB_SHA, GITHUB_EVENT_NAME
# and GITHUB_RUN_NUMBER from the CI.
set -euo pipefail

if [ $# -eq 0 ]; then
  echo "Usage: $0 <file>..." >&2
  exit 1
fi

date="$(date -u +%Y-%m-%d)"
notes="Programs built on $date from the development version, at the commit $GITHUB_SHA. \
They may be unstable. They run without installing anything else on Linux \
(glibc 2.28 or later), macOS (10.15 or later) and Windows 10 or later.

The macOS programs are not signed: after extracting them, run \
\`xattr -dr com.apple.quarantine\` on their directory."

tag="nightly-$date-${GITHUB_SHA:0:7}"
# A manual build can come after another one of the same commit, on the same day
if [ "${GITHUB_EVENT_NAME:-}" = workflow_dispatch ]; then
  tag="$tag-$GITHUB_RUN_NUMBER"
fi
export GH_REPO="$GITHUB_REPOSITORY"
# This uploads the files to a draft first, as they can't be added afterwards
gh release create "$tag" --target "$GITHUB_SHA" \
  --prerelease --latest=false --title "Nightly build $date" --notes "$notes" "$@"

# Only now, so that there is always one
others="$(gh api "repos/$GITHUB_REPOSITORY/releases?per_page=100" --jq \
  ".[] | select((.tag_name | startswith(\"nightly\")) and .tag_name != \"$tag\") | \"\(.draft) \(.id) \(.tag_name)\"")"
while read -r draft id other; do
  if [ "$draft" = true ]; then
    # Left by a build which failed to upload its files. It has no tag to delete.
    gh api -X DELETE "repos/$GITHUB_REPOSITORY/releases/$id"
  elif [ "$draft" = false ]; then
    gh release delete "$other" --cleanup-tag --yes
  fi
done <<< "$others"
