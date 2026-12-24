#!/bin/bash
# Run each of the programs once on a small instrument.
#
# Usage: check-programs.sh <directory of the programs>
# Set CHECK_UI to also open the debug UI, which needs a display with OpenGL.
set -euo pipefail

bin="${1:?Usage: $0 <directory of the programs>}"
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT

fail() {
  echo "$1" >&2
  exit 1
}

echo '<region> sample=*sine key=60 pitch_random=100' > "$tmp/test.sfz"
# One track, with a note 60 of one beat
{
  printf 'MThd\0\0\0\6\0\0\0\1\0\140'
  printf 'MTrk\0\0\0\14\0\220\74\144\140\200\74\0\0\377\57\0'
} > "$tmp/test.mid"

echo "sfizz_render"
"$bin/sfizz_render" --sfz "$tmp/test.sfz" --midi "$tmp/test.mid" --wav "$tmp/test.wav"
[ "$(wc -c < "$tmp/test.wav")" -gt 10000 ] || fail "The rendered file is too short"

echo "sfizz_unrandomize"
"$bin/sfizz_unrandomize" -i "$tmp/test.sfz" -o "$tmp/out.sfz"
grep -q 'sample=\*sine' "$tmp/out.sfz" || fail "The region is not in the output"
if grep -q pitch_random "$tmp/out.sfz"; then
  fail "The random opcode is still in the output"
fi

echo "sfizz_preprocessor"
"$bin/sfizz_preprocessor" "$tmp/test.sfz" | grep 'sample=\*sine'

echo "sfizz_importer"
# It fails without a file, after it lists the formats
{ "$bin/sfizz_importer" 2>&1 || true; } | grep -A 10 "Supported formats"

if [ -n "${CHECK_UI:-}" ]; then
  echo "sfizz_ui"
  # It runs until its window is closed
  status=0
  timeout 10 "$bin/sfizz_ui" "$tmp/test.sfz" || status=$?
  [ "$status" -eq 124 ] || fail "The debug UI stopped with the status $status"
fi
