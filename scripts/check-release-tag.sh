#!/bin/bash
# Check that a tag can be released: its commit must be on the main branch, and its
# version must be the one of CMakeLists.txt. A tag for a version before the release
# has a suffix too, such as 2.0.0-rc1.
#
# Usage: check-release-tag.sh <tag> <main branch>
# The command line tool of GitHub finds the repository, or takes it from GH_REPO.
set -euo pipefail

if [ $# -ne 2 ]; then
  echo "Usage: $0 <tag> <main branch>" >&2
  exit 1
fi
tag="$1"
branch="$2"
source_dir="$(cd "$(dirname "$0")/.." && pwd)"

# The first line with only a version is the one of project()
version="$(sed -nE '/^ +VERSION +([0-9]+(\.[0-9]+)+)$/{s//\1/p;q;}' "$source_dir/CMakeLists.txt")"
if [ -z "$version" ]; then
  echo "There is no version in CMakeLists.txt, or not as this script expects it" >&2
  exit 1
fi

suffix="${tag#"$version"}"
if [ "$tag" != "$version$suffix" ] || ! [[ "$suffix" =~ ^(-[0-9A-Za-z][0-9A-Za-z._-]*)?$ ]]; then
  echo "The tag $tag is neither the version $version of CMakeLists.txt, nor this version with a suffix such as -rc1" >&2
  exit 1
fi

# The state of the tag, compared to the branch
status="$(gh api "repos/{owner}/{repo}/compare/refs/heads/$branch...refs/tags/$tag" --jq .status)"
if [ "$status" != identical ] && [ "$status" != behind ]; then
  echo "The tag $tag is not on the branch $branch" >&2
  exit 1
fi
echo "The tag $tag is on $branch, with the version $version"
