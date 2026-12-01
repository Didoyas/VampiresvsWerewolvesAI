# Rules: what is confirmed and what is still open

Three sources, in order of authority: the **real server**, then
`Project_description.pdf`, then the user's notes and the whiteboard photo.
Nothing here is guessed; anything unresolved stays in the "open" table and is
represented by a flag in `vvw/rules.py::Unknowns`.

Probes use `tools/probe_server.py`, which drives a scripted game and records
every board and move to `docs/probes/*.json`. Those recordings are replayed by
`tests/test_server_conformance.py`, so the server's answers keep being checked
against our simulator on machines without the Windows binary.

---

## Confirmed against the real server

| # | Question | Answer | Evidence |
|---|----------|--------|----------|
| 1 | Is x the column and y the row? | **Yes.** | `SET` gave rows=50, columns=40 for a map declaring `Rows="50" Columns="40"`; 200 legal turns followed |
| 2 | Does UPD carry absolute cell contents or deltas? | **Absolute.** A vacated cell arrives with all counts zero. | `UPD 02 │ 1E-00-00-11-00 │ 1D-00-00-00-00`: (30,0) gains 17 vampires, (29,0) is sent empty |
| 3 | Does the server accept our MOV framing? | **Yes**, 200 consecutive moves, no cheating warning. | `MOV: les mouvements sont en cours de calculs`, every turn |
| 4 | Does the game stop at 200? | **Yes**, the trace ends at `Coup n°200`. | `MaxPlays=200` |
| 5 | Are END and BYE sent on one socket? | **Yes.** | `Envoi de END et BYE et fermeture de la socket aux Vampires` |
| 6 | Is `MaxPlays=200` per player or shared? | **Shared, so about 100 turns each.** | Config comments it "pour une partie"; the one-player probe counted one per *our* turn to 200; user confirmed 100 each |
| 7 | Does a deterministic 1.5x win cost the attacker anything? | **No, it is free.** 6 vampires took 4 werewolves and the cell ended holding all 6. | `freewin` probe; `test_a_deterministic_win_costs_the_attacker_nothing` |
| 8 | Do several moves into one cell merge before the fight? | **Yes, they merge first.** 3 + 3 entering one cell beat 4 defenders outright, which only clears the 1.5x bar at 6. | `merge` probe; `test_moves_into_one_cell_merge_before_the_fight` |
| 9 | Do the shipped maps share one symmetry? | **No.** Generated maps rotate 180 degrees; hand-made `thetrap.xml` mirrors about its horizontal axis. | `tests/test_maps.py::test_which_symmetry_each_map_uses` |

Server configuration, matching the whiteboard photo:

```
MaxGameDuration  00:05:00     5 minutes
MaxPlayDuration  00:00:02     2 seconds per move
MaxPlays         200          shared across both players
```

### Gotcha: the server crashes on maps containing an XML comment

Any `<!-- ... -->` in a map file makes the GUI throw
`System.InvalidCastException` in `VVSW.Controls.TotalCounterConverter` before
it opens the socket. Isolated by bisection: a known-good map plus one comment
crashes; the same geometry without comments runs. **The P2 map generator must
not emit comments.**

Four earlier guesses at this crash were wrong and are recorded so they are not
retried: two starting cells per species, a map with no humans, unequal starting
populations, and humans not being equidistant. Each of those runs fine.

---

## Open

| # | Question | Why it matters | How to settle it |
|---|----------|----------------|------------------|
| 1 | Are humans converted when attackers win a random battle? | The PDF says yes; Shrey's report cites a team clarification saying no. It changes the value of attacking a house understrength. | Probe a house attacked understrength, repeated until a win is observed, and read the resulting UPD. Flag: `Unknowns.humans_convert_in_random_battle`, currently following the PDF |
| 2 | What happens above 255 in one group? | The count field is one byte. The bigtest run peaked at 151, so it was never exercised, and a silent wrap would be fatal on a large map. | Build a map whose reachable total exceeds 255 and walk one group over the line. Flag: `Unknowns.max_count_per_move` |

Both are observable; neither needs the instructor. Until the 255 question is
answered, `vvw/mapgen.py` keeps every generated map under
`SAFE_POPULATION_CAP`, and `encode_mov` refuses any count that would not fit
in a byte rather than letting it wrap silently.
