#!/bin/bash
# Check that a tag can be released: its commit must be on the main branch, and its
# version must be the one of CMakeLists.txt. The part after a dash, such as in
# 2.0.0-rc1, is for a version before the release and is left out.
#
# Usage: check-release-tag.sh <tag> <main branch>
# GH_TOKEN and GH_REPO are those of the command line tool of GitHub.
set -euo pipefail

if [ $# -ne 2 ]; then
  echo "Usage: $0 <tag> <main branch>" >&2
  exit 1
fi
tag="$1"
branch="$2"
source_dir="$(cd "$(dirname "$0")/.." && pwd)"

# The first line with only a version is the one of project()
version="$(sed -nE 's/^ +VERSION +([0-9]+(\.[0-9]+)+)$/\1/p' "$source_dir/CMakeLists.txt" | head -n 1)"
if [ "${tag%%-*}" != "$version" ]; then
  echo "The tag $tag doesn't match the version $version of CMakeLists.txt" >&2
  exit 1
fi

# The state of the tag, compared to the branch
status="$(gh api "repos/$GH_REPO/compare/$branch...$tag" --jq .status)"
if [ "$status" != identical ] && [ "$status" != behind ]; then
  echo "The tag $tag is not on the branch $branch" >&2
  exit 1
fi
echo "The tag $tag is on $branch, with the version $version"
