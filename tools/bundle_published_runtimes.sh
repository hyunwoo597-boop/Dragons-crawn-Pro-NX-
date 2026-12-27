#!/usr/bin/env bash
# PS4NX installer: puts the two published runtimes into installer/romfs, each checked against the size and SHA-256 its
# version.txt names. Dragon's Crown Pro's comes from the distribution repository's main branch, the one other titles
# (Odin Sphere ...) run on from its odin-update branch: the same files the games' own online updates give.
#   tools/bundle_published_runtimes.sh [other-only]      other-only: runtime/main was just built here, keep it
set -euo pipefail
cd "$(dirname "$0")/.."
base=https://raw.githubusercontent.com/hyunwoo597-boop/Dragons-Cruwn-for-Switch-
fetch() { # branch, folder
  local dir=installer/romfs/$2 tag size sha
  mkdir -p "$dir"
  curl -fsSL --retry 4 "$base/$1/version.txt" -o "$dir/version.fetched"
  { read -r tag; read -r size; read -r sha; } < "$dir/version.fetched"
  curl -fsSL --retry 4 "$base/$1/main" -o "$dir/main"
  [ "$(stat -c %s "$dir/main")" = "$size" ] || { echo "$1: size differs from version.txt"; exit 1; }
  echo "$sha  $dir/main" | sha256sum -c -
  [ "$(head -c4 "$dir/main")" = NSO0 ] || { echo "$1: not an NSO"; exit 1; }
  rm "$dir/version.fetched"
  case $tag in
    ps4nx-odin-*) echo "Odin Sphere ${tag#ps4nx-odin-}" ;;
    ps4nx-*) local n=${tag#ps4nx-}; echo "DQP-NX $((3 + (n - 191) / 10)).$(((n - 191) % 10))" ;;
    *) echo "$tag" ;;
  esac > "$dir/version.txt"
  echo "$2: $tag = $(cat "$dir/version.txt")"
}
[ "${1:-}" = other-only ] || fetch main runtime
fetch odin-update runtime_other
for d in runtime runtime_other; do
  mkdir -p installer/romfs/$d
  npdmtool installer/runtime_npdm/ps4nx.json installer/romfs/$d/main.npdm
  cp installer/runtime_nx.ini installer/romfs/$d/nx.ini
done
