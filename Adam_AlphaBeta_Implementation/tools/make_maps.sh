#!/bin/sh
# make_maps.sh - Generates maps with the PROFESSOR'S MapGenerator.exe, for
# local tournaments (selfplay --maps maps/generated).
#
# Usage:   tools/make_maps.sh COUNT [OUTPUT_DIR [PREFIX]]
#          defaults: maps/generated, prefix g (maps/holdout uses prefix h,
#          so that map names never collide between the two sets)
# Needs:   tools/MapGenerator/MapGenerator.exe (copy it there from VvsWUtils).
#          From WSL it runs directly (WSL can start Windows programs);
#          on Linux it needs Mono (sudo apt install mono-runtime).
#
# Like the professor's maps: square boards of 10, 20, 30, 40 or 50 cells,
# 5 to 15 "homes". MapGenerator's "homes" = PAIRS of human groups (each
# group and its mirror), so 5..15 homes = 10..30 human groups.
set -e
cd "$(dirname "$0")/.."
COUNT=${1:?usage: tools/make_maps.sh COUNT [OUTPUT_DIR [PREFIX]]}
OUT=${2:-maps/generated}
PREFIX=${3:-g}
EXE=tools/MapGenerator/MapGenerator.exe
[ -f "$EXE" ] || { echo "Missing $EXE (copy it from VvsWUtils/Maps)"; exit 1; }
if command -v mono >/dev/null 2>&1; then RUN="mono $EXE"; else RUN="./$EXE"; fi
mkdir -p "$OUT"
i=1
while [ "$i" -le "$COUNT" ]; do
    SIZE=$(( (($(od -An -N2 -tu2 /dev/urandom) % 5) + 1) * 10 ))   # 10..50
    HOMES=$(( ($(od -An -N2 -tu2 /dev/urandom) % 11) + 5 ))        # 5..15
    FILE="$OUT/${PREFIX}$(printf %03d "$i")_${SIZE}x${SIZE}_h${HOMES}.xml"
    $RUN "$SIZE" "$SIZE" "$HOMES" "$FILE"
    i=$((i + 1))
done
echo "$COUNT maps written to $OUT"
