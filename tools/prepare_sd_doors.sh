#!/bin/sh
# SD door packs for every surveyed floor: door tables (<prefix>.c3d), treasure
# tables (<prefix>.c3r) and the door models the tables name (<prefix>_obj<n>.c3t),
# ready for sdmc:/3ds/Colosseum3DS/boot/.
#
#   C3_FLOOR_SURVEY=<floor-survey.json> tools/prepare_sd_doors.sh <disc> <models> <output> [prepare|compress|check|all]
#
# <models> is a colon-separated list of directories holding the door models,
# searched in order: tools/prepare_tour.py output first, then any floor whose
# tour failed (prepare_floor.py output of that floor).
# C3_FLOOR_MANIFESTS (optional) is a colon-separated list of prepare_floor.py
# manifests whose object packs keep an elevator's cabin part (door type 2 rows,
# e.g. f019 rows 138/139, f01b row 140, f02f row 141); those packs must come
# first in <models>. Without them an elevator row records no part bone and
# native C5 skips the walk-in, ride and step-out (story_lift_fallback).
# prepare  prepare_story.py --doors-only --surveyed --door-models <each models dir>
# compress tools/compress_packs.py --codec zstd --max-texture 512 (needs numpy and zstd;
#          the gcc host container has neither, so run this step in WSL Ubuntu)
# check    tools/check_door_packs.py: fails when a floor with door rows has no door
#          table, or a table, treasure table or door model is missing from <output>
# all      the three in order (default)
set -eu
[ $# -ge 3 ] || { sed -n '2,18p' "$0" >&2; exit 2; }
disc=$1 models=$2 output=$3 step=${4:-all}
tools=$(dirname "$0")
case $step in prepare|all)
  [ -n "${C3_FLOOR_SURVEY:-}" ] || { echo "C3_FLOOR_SURVEY is not set" >&2; exit 2; }
  set --
  old_ifs=$IFS; IFS=:
  for dir in $models; do set -- "$@" --door-models "$dir"; done
  for manifest in ${C3_FLOOR_MANIFESTS:-}; do set -- "$@" --floor-manifest "$manifest"; done
  IFS=$old_ifs
  python3 "$tools/prepare_story.py" --disc "$disc" --output "$output" --doors-only --surveyed "$@" \
    >"$output.prepare.json"
  echo "prepared $(ls "$output" | wc -l) files in $output" ;;
esac
case $step in compress|all)
  python3 "$tools/compress_packs.py" "$output" --codec zstd --max-texture 512 ;;
esac
case $step in check|compress|all)
  python3 "$tools/check_door_packs.py" --doors "$output" --boot "$output" ;;
esac
