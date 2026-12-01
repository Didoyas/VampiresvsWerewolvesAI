#!/bin/bash
# Test C - does attacking humans with EXACTLY as many creatures (A = H) always
# convert them (PDF), or is it a coin flip (P = 0.5)?
#
# Server: load tools/test_c/test_c.xml and set MaxPlays=5 (5 MOVs: the game
# ends a few seconds after the test). Our vampires (4) start next to 4 humans,
# with 8 more humans behind them: our AI attacks 4 vs 4, then 8 vs 8.
#
# Run from the project root, in WSL:   tools/test_c/test_c.sh PORT [GAMES]
# (GAMES defaults to 10). Before each game it waits for Enter, so you can
# restart the game in the server window if it needs it.
#
# Each game starts our AI first (= vampires) and a random bot second (far away).
# Result per attack: "converted" (what the PDF says) or "NOT converted" (the
# server's board differed from the certain conversion we predicted).

PORT=${1:?usage: tools/test_c/test_c.sh PORT [GAMES]}
GAMES=${2:-10}
VVW=${VVW:-./vvw.exe}
OUT=logs/test_c
mkdir -p "$OUT"

for i in $(seq 1 "$GAMES"); do
    read -r -p "Game $i/$GAMES: press Enter when the server is ready... "
    "$VVW" --name TestC --log "$OUT/game$i.log" 127.0.0.1 "$PORT" > /dev/null 2>&1 &
    sleep 1
    "$VVW" --name Opponent --bot random --log "$OUT/opponent$i.log" 127.0.0.1 "$PORT" > /dev/null 2>&1 &
    wait
done

# Each A = H attack is followed by the check of the next UPD.
ok=0; bad=0
for f in "$OUT"/game*.log; do
    awk -v file="$f" '
        $1 == "fight:" && $7 == "humans:" && $8 ~ /^conversion/ && $4 == $6 { pending = pending " " $4 "v" $6 }
        $1 == "prediction" && $2 == "check:" && pending != "" {
            res = ($6 == 0) ? "converted" : "NOT converted"
            n = split(pending, a, " ")
            for (k = 1; k <= n; k++) print file ": " a[k] " -> " res
            pending = ""
        }' "$f"
done | tee "$OUT/summary.txt"
ok=$(grep -c " -> converted" "$OUT/summary.txt")
bad=$(grep -c "NOT converted" "$OUT/summary.txt")
echo "A = H attacks: $ok converted, $bad NOT converted"
echo "(all converted over 10+ attacks = PDF rule; about half not = coin flip)"
