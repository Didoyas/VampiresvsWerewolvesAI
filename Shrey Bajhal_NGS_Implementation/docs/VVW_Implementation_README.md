# Vampires vs Werewolves — Agent Implementation Overview

This document presents the architecture, decision-making approach, principal implementation modules, and verification evidence for the C++ Vampires vs Werewolves agent in this repository. It is intended to support technical review of the submitted implementation and to provide a navigable reference to the source code.

The executable is an NGS-inspired agent integrated with a TCP game client. The document distinguishes implemented code paths from heuristic approximations, automated test coverage, and known implementation limitations. It does not claim that heuristic objectives guarantee strategic success or that unit tests establish complete equivalence with the official server.

For Windows prerequisites, dependency installation, build commands, test commands, and server connection instructions, see the repository-root [`README.md`](../README.md).

---

## 1. Implementation at a glance

The executable is a TCP client connected to an NGS-backed decision engine. The client owns the game protocol and board reconstruction; the decision engine receives a platform-independent board model and returns a complete turn plan.

```text
Official game server
        |
        | SET / HUM / HME / MAP / UPD
        v
vvws_cpp_client/client.cpp
  - TCP connection and binary protocol
  - reconstructs the live game state
  - converts it to the shared BoardState
  - calls the decision engine
  - serializes the selected plan as MOV
        |
        v
common/include/vvw/game/
  - shared types and board representation
  - DecisionEngine interface and factory declaration
  - game-horizon tracking
        |
        v
ngs/src/ngs_decision_engine.cpp
  - adapts the generic interface to the NGS Agent
  - emits optional NGS diagnostics
        |
        v
ngs/src/agent.cpp
  - per-game orchestration and history
  - candidate generation, search, validation and fallback
        |
        +--> multi_move_candidate_generator.cpp
        |      per-group target/role assignment and complete plans
        |
        +--> opponent_history.cpp / opponent_predictor.cpp
        |      board snapshots and heuristic response support
        |
        +--> opponent_search.cpp
        |      bounded root ranking and opponent-response simulation
        |
        +--> transition_engine.cpp / evaluation.cpp
               simulated game transitions and board scoring
```

The CMake project is `vvws_cpp_client/CMakeLists.txt`. It builds the NGS source files into the static library `vvws_ngs`, then links that library into the production executable `vvws_client`.

## 2. Repository map

```text
VampiresvsWerewolvesAI-sb-new/
├── README.md                         Windows setup, build, test and run guide
├── docs/
│   └── IMPLEMENTATION.md             This document
├── common/
│   └── include/vvw/game/
│       ├── types.hpp                 Shared board, move, plan and species types
│       ├── decision_engine.hpp       Algorithm-independent interface
│       ├── decision_engine_factory.hpp
│       ├── decision_engine_factory.cpp
│       ├── game_horizon_tracker.hpp  Per-side ply and elapsed-time tracking
│       └── tests/                    Shared interface contract test
├── ngs/
│   ├── src/                          NGS agent implementation
│   └── tests/                        NGS unit tests
├── vvws_cpp_client/
│   ├── client.cpp                    TCP protocol client and game lifecycle
│   ├── CMakeLists.txt                Production targets and CTest registration
│   ├── cmake/toolchains/             MinGW cross-compilation toolchain file
│   └── tests/                        C++ mock-server integration test
└── tools/
    └── self_play_benchmark/          Python benchmark, parsing and capture tools
```

Keep `common/`, `ngs/`, and `vvws_cpp_client/` as sibling directories. The CMake file uses relative paths to compile shared and NGS source files from the client project.

## 3. Shared data model and client boundary

### 3.1 Core types

The canonical shared types are declared in `common/include/vvw/game/types.hpp`:

| Type | Purpose |
|---|---|
| `Position` | Integer board coordinate (`x`, `y`). |
| `Species` | `Unknown`, `Vampires`, or `Werewolves`. |
| `Cell` | Human, vampire and werewolf populations plus the `isHouse` flag. |
| `Move` | One movement: source, population count and destination. |
| `TurnPlan` | A vector of movements forming one complete action for a turn. |
| `PlyFootprint` | Optional source/destination metadata for a known previous ply. |
| `GameHorizon` | Remaining-ply and remaining-time information. |
| `BoardState` | Dimensions, row-major cells, our species, ply metadata and horizon. |

`BoardState::index()` uses row-major indexing:

```text
index = y * columns + x
```

The board's `inBounds()`, `at()` and `hasValidStorage()` methods are used throughout the NGS implementation to avoid duplicating board indexing and storage checks.

### 3.2 Algorithm-independent decision interface

`common/include/vvw/game/decision_engine.hpp` defines `vvw::game::DecisionEngine`:

- `onGameStart(initialBoard)` is called once after the initial board is available.
- `chooseMove(board)` returns one complete `TurnPlan` for each `UPD`.
- A deadline-aware overload exists for callers that supply an absolute `steady_clock` deadline. An implementation that does not override it receives the compatibility default, which simply calls the non-deadline overload.

The client does not include NGS implementation headers. It creates the engine through `makeDecisionEngine(ourSpecies)`, declared in `decision_engine_factory.hpp`. The linked factory returns `NgsDecisionEngine` for a known species.

### 3.3 End-to-end game lifecycle

The production client lifecycle in `vvws_cpp_client/client.cpp` is:

1. Connect to the server and send the player-name (`NME`) packet.
2. Receive the initial `SET`, `HUM`, `HME`, and `MAP` messages.
3. Reconstruct the initial game state and identify the player's species.
4. Create one decision engine for that game and call `onGameStart()` with the initial board.
5. For each `UPD`, apply the cell updates and create a fresh shared `BoardState`.
6. Call `DecisionEngine::chooseMove(board)`.
7. Convert the returned plan to protocol movements and send one `MOV` packet.
8. On `END`, destroy the per-game engine and wait for the next game setup. On `BYE`, close the connection.

Useful client functions and sections:

| Location / function | Responsibility |
|---|---|
| `ClientSocket::readMessage()` | Reads and decodes server messages. |
| `ClientSocket::sendMoves()` | Encodes and sends a `MOV` packet. |
| `toGameBoardState()` | Converts the client's `GameState` into shared `BoardState`. |
| `toProtocolMoves()` | Checks protocol field ranges and converts a `TurnPlan` to wire movements. |
| `receiveInitialState()` | Processes the initial `SET/HUM/HME/MAP` sequence. |
| `playConnection()` | Manages the game lifecycle and invokes the decision engine. |
| `runClient()` | Parses the endpoint arguments and starts the client connection. |

The protocol encodes each movement count in one byte. `toProtocolMoves()` rejects a zero or greater-than-255 movement count, coordinates outside the board/wire range, and plans containing more than 255 movement records. The agent's local movement validator applies the plan constraints implemented in this repository before a plan is selected. Passing that validator is not, by itself, proof that the official server will accept every possible plan.

### 3.4 Live protocol inputs and cross-turn movement footprints

The `MAP` and `UPD` messages provide board-cell values; they do not include the preceding player's `MOV` source/destination records. The client converts each observation into a fresh `BoardState` and sets `board.previousPly.known = false`. It does not reconstruct movement paths from sparse board changes or persist a complete prior-turn footprint in the live board state. The agent can use board snapshots for occupancy and house-approach statistics, but those observations are not equivalent to confirmed movement records.

The local `validateTurnPlan()` function checks source/destination conflicts within the current complete `TurnPlan`. It rejects a plan in which a cell is both a source and a destination in that same plan. It does not reject a current-turn source solely because that coordinate was a destination in the player's preceding turn. The test `ngs/tests/movement_rules_test.cpp::testPreviousPlyFootprintDoesNotRestrictMovement()` explicitly covers this implementation behaviour.

For example, the following sequence is allowed by the local validator:

```text
Our turn 1:       A -> B
Opponent's turn:  opponent submits a move
Our turn 2:       B -> C
```

This describes the behaviour of the repository's local validator and its tests. It should not be read as an independent interpretation of the official game rules or as a claim that every possible cross-turn movement sequence has been verified against the official server.

### 3.5 Game horizon

`common/include/vvw/game/game_horizon_tracker.hpp` contains `GameHorizonTracker`:

- `observeUpdate(changedCellCount, receivedAt)` updates the observed opponent-ply count and establishes the local time baseline.
- `recordOurMoveSent()` increments our observed ply count after the client sends `MOV`.
- `snapshot(now)` produces the `GameHorizon` passed into the evaluator and strategic candidate prioritisation.

The server does not send an official ply ID or game-start timestamp. The tracker uses the observed alternating-update sequence and starts its elapsed-time baseline at the first `UPD` received by this client. Its time value is therefore a local estimate, not the server's exact elapsed-time counter.

## 4. NGS decision pipeline

The main orchestration is `Agent::chooseMove()` in `ngs/src/agent.cpp`. The order is important because later stages operate under a bounded turn budget and a fallback plan that passes the repository's local validator is prepared before the expensive work begins.

### Stage 1 — Validate the board and prepare a safety fallback

`Agent::chooseMove(board, deadline)` checks board storage and species consistency. It then calls the internal `makeEmergencyFallback()` routine to find the first one-movement plan accepted by the repository's local validator. This fallback is deliberately simple; it is not intended to be strategically strong.

### Stage 2 — Record the current observation

The `Agent` owns an `OpponentHistory` instance for the current game. It records the initial `MAP` in `observeInitialState()` and records each subsequent board in `chooseMove()` using `OpponentHistory::recordObservation()`.

The internal history sequence is local bookkeeping. It is not a server-provided official turn number.

### Stage 3 — Generate complete candidate plans

`generateMultiMoveCandidates()` in `ngs/src/multi_move_candidate_generator.cpp` creates a bounded portfolio of complete `TurnPlan` candidates. Returned candidates are checked by the repository's local `validateTurnPlan()` function; the term *valid* in this document refers to that implementation check, not an independently verified guarantee of official-server acceptance.

Its first stage calls `generateSingleMoveCandidates()` from `candidate_generator.cpp`. The single-move generator examines the eight adjacent cells around each friendly group and creates candidate movement-count variants. The default split ratios are one quarter, one half, three quarters and the full source population; counts are rounded up and capped at the one-byte movement limit.

The multi-move generator then builds compound plans, including:

- **Splits:** movements from one source group to different destinations, with cumulative outgoing population constrained by the validator.
- **Merges:** movements from different friendly sources to a shared destination, so arrivals can combine.
- **General multi-source plans:** coordinated alternatives that combine several movement records.

Generated plans are checked by `validateTurnPlan()`. The generator does not select multiple plans to execute; it produces alternatives, and the search ultimately selects one complete plan.

### Stage 4 — Assign per-group strategic priorities

The coordination logic inside `multi_move_candidate_generator.cpp` builds temporary `GroupDirective` assignments through `buildCoordination()`. The available role values are declared by `GroupStrategy` in `multi_move_candidate_generator.hpp`. These are **per-decision heuristic assignments**, not persistent group objects or long-lived objectives. The assignment sequence in the current implementation is: defense, immediate attack, solo house assignment, two-group house assignment, endgame policy, then ordinary-human expansion. A group receives at most one primary role in a generation call.

| Strategy | What the current code does | Implementation status | Unit-test evidence |
|---|---|---|---|
| `Defend` | Detects a group threatened by the aggregate population of adjacent enemy groups when the deterministic 1.5:1 attack threshold is reached. Move prioritisation can favour increasing distance from the nearest enemy and moving closer to a friendly group. | **Implemented as a reactive, per-decision heuristic.** It is not a persistent defensive plan or a house-protection system. | `testThreatenedGroupIsExplicitlyAssignedDefenseStrategy`; `testThreatenedGroupPrioritizesRetreatAndReinforcement`. |
| `AttackEnemy` | Assigns an otherwise-unassigned group to an adjacent enemy group that it can defeat at the deterministic 1.5:1 threshold. Immediate winning attacks receive move-priority support. | **Implemented as a basic tactical assignment.** It does not implement long-range pursuit, multi-group hunting, or interception. | `testStrategicAttackPolicyPrioritizesDeterministicWin`. |
| `CaptureHouse` | Assigns eligible groups to distinct active houses when a group's current population is at least the house's current human population. Assignment utility considers distance, force ratio, and house population. | **Implemented as target assignment and movement prioritisation.** It is not complete route planning and does not guarantee capture. | `testBestDirectionIsSelectedForViableHouse`; `testHighPriorityHouseApproachSurvivesSingleMoveQuota`; `testIndependentGroupsReceiveDistinctHouseObjectives`. |
| `CoordinateHouseCapture` | Assigns two unassigned groups to the same active house when their combined current population is at least the house's human population. The generator also creates merge plans in which distinct sources move to a shared destination and their arrivals are aggregated. | **Implemented as bounded pair assignment and merge-candidate generation.** It does not maintain a persistent pair, plan a multi-turn rendezvous, or guarantee safe convergence. | `testMergePlansCombineGroupsToCaptureOneHouse`; `testSplitAndMergePlansStayWithinSharedPairQuota`. |
| `EndgamePreserve` | When the horizon estimate is valid, remaining-horizon fraction is at most 20%, and our total creature population is greater, gives otherwise-unassigned groups priority to moves that increase distance from the nearest enemy. | **Implemented in the candidate-generation code; dedicated policy-test coverage is absent.** It is not a multi-turn kiting policy and does not establish that the game is already won. | No dedicated endgame-policy test is registered in the current CTest configuration. |
| `EndgamePressure` | Under the same valid-horizon/20% condition, when behind in total creature population, assigns an otherwise-unassigned group to an enemy within six Chebyshev cells that it can defeat at the deterministic 1.5:1 threshold. Moves reducing distance to that target receive a priority bonus. | **Implemented in the candidate-generation code; dedicated policy-test coverage is absent.** It is not coordinated pursuit or interception. | No dedicated endgame-policy test is registered in the current CTest configuration. |
| `ExpandHumans` | Assigns eligible groups to distinct ordinary human-occupied cells. A group is eligible only when its current population is at least the target cell's human population. Up to three candidate targets per group are ranked using Chebyshev distance and human population before distinct targets are allocated. | **Implemented as basic target assignment.** It is not obstacle-aware route planning or a risk-versus-reward model. | `testStrategicExpansionAssignsDistinctFeasibleHumanTargets`. |

The status column describes the presence and scope of the corresponding code path. Test names identify selected behaviours exercised by unit tests; they are not evidence of strategic effectiveness, general-case correctness, or official-server equivalence. A role is not guaranteed to be selected on every turn or to produce a particular outcome: it influences candidate priorities, while candidate quotas, local validation, transition simulation, and opponent-response search determine the selected plan.

**Capabilities that are incomplete or not implemented as full multi-turn systems in this repository snapshot:**

| Capability | Status | Current boundary |
|---|---|---|
| Persistent group objectives and assignment hysteresis | **Not implemented** | Assignments are rebuilt from the current board; group identities and objectives are not retained across decisions. |
| Progress, stall and movement-cycle detection with objective recovery | **Not implemented** | There is no complete objective-progress monitor that detects repeated reversals or reassigns stalled groups. |
| Post-capture consolidation lifecycle | **Partially implemented** | Pair assignments and merge candidates exist, but there is no persistent lifecycle that verifies convergence, detects lack of progress and selects the next objective after capture. |
| Coordinated multi-group enemy hunting and enemy interception | **Not implemented** | `AttackEnemy` covers an adjacent deterministic attack by one group; there is no dedicated multi-group hunt or opponent-destination interception policy. |
| Strategic defence of valuable houses | **Not implemented** | `Defend` reacts to threats against friendly groups; it does not assign groups to protect houses as a separate objective. |
| Full escort / reinforcement strategy | **Partially implemented** | `Defend` can prefer moving toward the nearest friendly group, but there is no persistent escort role or sustained reinforcement objective. |
| Advanced risk-aware expansion and multi-turn kiting | **Partially implemented** | Expansion uses a simple target utility, and threat/endgame rules provide local movement priorities; there is no full risk-versus-reward route planner or sustained kiting policy. |

These labels describe the current source snapshot. They do not imply that work is actively underway or provide a development schedule.

**Important scope distinction:** assignments are rebuilt from the current board during each candidate-generation call. The `Agent` does not store persistent group identities or long-lived strategic objectives. A group can receive a different assignment on the next decision as the board changes.

### Stage 5 — Bound and diversify the candidate portfolio

The generator creates a limited number of one-, two-, three- and four-movement plans, prioritising coverage of different source groups and useful target patterns. It uses source/destination buckets, candidate priorities and duplicate checks to keep the portfolio bounded.

Default own-side generation limits are configured in `AgentOptions::AgentOptions()` in `agent.cpp`:

| Plan class | Maximum candidate quota |
|---|---:|
| One movement | 32 |
| Two movements | 48 |
| Three movements | 16 |
| Four movements | 4 |
| **Total quota** | **100** |

Additional limits are two variants per selected source combination and 1,500 compound-plan construction attempts. These are quotas and caps, not guaranteed candidate counts; a board may produce fewer locally valid candidate plans, and the shared deadline can stop generation early.

### Stage 6 — Rank our root candidates

`searchTurnCandidates()` in `opponent_search.cpp` invokes `rankTurnCandidates()` from `candidate_ranker.cpp` before examining opponent replies.

For each candidate, the ranker:

1. Applies the complete candidate using `applyTurnPlan()`.
2. Evaluates the resulting board using `evaluatePosition()` from our perspective, with the opponent as the next side to move.
3. Uses the configured simulation count for stochastic outcomes.
4. Sorts candidates by descending score.

The default `AgentOptions` config sets root ranking to evaluate up to 100 candidates with one simulation per candidate, then keeps at most the top four for opponent-response search.

### Stage 7 — Generate and select opponent responses

For each shortlisted root plan, `searchCore()` in `opponent_search.cpp`:

1. Applies our root plan to obtain the post-move board.
2. Calls `generateMultiMoveCandidates()` for the opponent, using smaller opponent-side quotas.
3. Scores each generated response for historical prediction support and a **cheap tactical-priority heuristic**. The latter scores moves into our occupied cells and moves onto human-occupied cells; it is a ranking proxy, not a proof that a response is the opponent's best reply.
4. Selects a union of positively prediction-supported responses and responses with a positive tactical-priority score, within the configured response cap. If prediction is unavailable or invalid, the history-aware API falls back to the tactical-score ranking.
5. Simulates each selected opponent plan with `applyTurnPlan()`.
6. Evaluates the resulting board from our perspective, with our side to move.

Default opponent generation limits are 24 single-movement, 32 two-movement and 12 three-movement candidates, at most three movements per plan, two variants per source combination, and 1,000 compound-plan attempts. The response-search shortlist is capped at eight unique responses per root simulation. It may select up to four positive-support prediction responses and up to eight responses with a positive tactical-priority score (the latter cap is stored in the option named `maxAdversarialOpponentResponses`), but the **combined union** cannot exceed eight. A response can belong to both selection groups. This is a bounded heuristic shortlist, not an exhaustive search of all opponent plans generated by the agent or a guarantee of finding the opponent's true best reply.

### Stage 8 — Combine expected and worst selected-response scores

For one root candidate, the selected opponent responses produce:

- An expected-response score: prediction-support-weighted mean when at least one positively supported response was successfully evaluated; otherwise a uniform mean over successfully evaluated responses.
- A worst-selected-response score: the minimum score among the successfully evaluated responses in that shortlist. It is **not** the minimum over every possible opponent response, because the opponent candidate set and shortlist are both bounded and heuristically selected.

The configured combined score is:

\[
Q = \frac{0.70E + 0.30W}{0.70 + 0.30}
\]

where `E` is the expected-response score and `W` is the worst selected-response score. `riskAversion` defaults to zero, so the additional standard-deviation penalty in `opponent_search.cpp` is inactive unless explicitly configured otherwise.

The search is a **bounded two-action-ply response evaluation**: one complete candidate `TurnPlan` for our side is simulated, then one selected opponent `TurnPlan` is simulated, and the resulting board is evaluated. Here, a ply is one player's complete plan, which may contain several movements. The search does not simulate our next plan after the opponent response. It is not a recursive many-turn minimax search, does not exhaustively enumerate all possible opponent plans, and the repository does not implement alpha-beta pruning or iterative deepening.

### Stage 9 — Return the best available locally validated plan

The agent prefers a completed opponent-response search result. If the response search times out after root ranking completed, it can use the best fully ranked root candidate. If search does not produce a usable result, it falls back to a generated candidate that passed the local validator; if candidate generation produced none, it uses the emergency fallback. `AgentDecision::method` reports which path produced the decision.

## 5. Movement validation and state simulation

These modules define the movement constraints enforced locally by the agent and the board result produced by its simulator. They do not, on their own, establish that every rule matches the official server.

### `ngs/src/movement_rules.cpp`

Main public function: `validateTurnPlan(board, plan, actingSpecies, options)`.

The local `validateTurnPlan()` implementation checks, among other conditions:

- Valid board storage and known acting species.
- A non-empty plan.
- Source and destination coordinates within the board.
- Eight-neighbour adjacency (horizontal, vertical or diagonal; no staying in place).
- Positive movement count no greater than 255.
- Source contains the acting species.
- Cumulative movements from one source do not exceed that source's population.
- Same-plan source/destination conflicts and aggregate destination population/wire limits.

A key implementation detail is that outgoing populations and incoming populations are aggregated by cell. A split cannot collectively send more creatures than exist at the source, and multiple arrivals to a destination are checked together. The same-plan conflict check rejects a cell that appears as both a source and a destination in one complete `TurnPlan`; it does not consult the previous plan's footprint. These statements describe implemented checks, not an independent certification against the official server.

### `ngs/src/transition_engine.cpp`

Main public functions:

- `attackerWinProbability(attackers, defenders)` calculates the random-battle attacker-win probability used by the simulator.
- `applyTurnPlan(board, plan, actingSpecies, randomEngine, options)` validates and simulates a complete plan on a copy of the input board.

The transition engine aggregates all outgoing and incoming movements, deducts all sources before resolving destinations, and resolves each destination once using its total incoming force. This makes multiple movements to one destination a combined arrival rather than separate sequential battles. It stores the just-applied plan's sources and destinations in `nextState.previousPly` as metadata, but the current validator does not use that footprint to block a later plan.

For creature-versus-creature encounters, the deterministic attacker victory condition is:

\[
2A \geq 3D
\]

where `A` is the attacking population and `D` the defending population. The equivalent condition is that attackers are at least 1.5 times defenders. If neither deterministic threshold is met, the simulator uses `attackerWinProbability()` and samples the battle using the supplied random engine.

Random survivor counts use a binomial distribution, which models independent survival events. The source comments explicitly identify this as an assumption to verify against the official server; treat exact stochastic parity with the server as unproven unless separately tested.

The `std::mt19937` engine is supplied by the caller so simulations can use reproducible seeds in tests and candidate comparisons.

## 6. Board evaluation

Main public function: `evaluatePosition(board, perspectiveSpecies, sideToMove, weights)` in `ngs/src/evaluation.cpp`.

A higher score is better for `perspectiveSpecies`. The evaluator combines six feature advantages:

\[
S = w_P\Delta P + w_H\Delta H + w_{House}\Delta House
  + w_C\Delta C + w_T\Delta T + w_F\Delta F
\]

| Feature | Meaning |
|---|---|
| Population (`ΔP`) | Our total creature population minus opponent total creature population. |
| Human potential (`ΔH`) | A bounded proximity score over human-occupied cells. It uses eight-neighbour distance fields from groups meeting the thresholds for one-human, two-human or larger targets; it is not a tactical route planner. |
| House potential (`ΔHouse`) | Proximity to active houses only from groups individually large enough to convert the house's current human population deterministically. |
| Consolidation (`ΔC`) | An **estimated population-feasible pair potential** for houses neither group can convert alone. It uses simplified Chebyshev-distance estimates to candidate meeting cells and then to the house; it does not simulate the movement sequence, opponent disruption, or guarantee that the pair will rendezvous or capture the house. A global check suppresses the signal if any group can already capture any active house alone, and pair evaluation is bounded to the largest 16 groups. |
| Threat (`ΔT`) | An estimate of expected defender losses from an immediate attack by `sideToMove`, aggregating adjacent attackers at each defended cell and using the simulator's combat-probability model; it is not a full opponent-turn simulation. The sign favours the perspective species when it is the side to move. |
| Fragmentation (`ΔF`) | Opponent penalty for small disconnected components minus our penalty; components below the configured useful-group threshold are penalised. |

The base values in the current `EvaluationWeights` initializer in `ngs/src/evaluation.hpp` are:

| Weight | Current value |
|---|---:|
| Population | 1.00 |
| Human potential | 0.35 |
| House potential | 0.30 |
| Consolidation potential | 0.30 |
| Threat exposure | 1.00 |
| Fragmentation | 0.20 |
| Minimum useful group population | 3 |

**Implementation note:** the `consolidationPotential` initializer is `0.30`, and this is the value used by the default evaluator before horizon adjustment. An adjacent source comment still refers to a zero weight; that comment is outdated. The evaluator's consolidation feature is an estimated positional signal, not a simulation of a complete multi-turn rendezvous.

### Horizon-aware weighting

When `BoardState::horizon` contains valid values, `effectiveWeightsFor()` in `evaluation.cpp` calculates the remaining horizon fraction from the minimum of our remaining plies, opponent remaining plies and remaining game time. It then increases the population and threat weights and reduces longer-term human, house, consolidation and fragmentation weights as endgame urgency rises. If the horizon is unknown or invalid, the evaluator keeps the base weights.

This is a smooth heuristic adjustment. It does not change movement-validation rules or create additional search depth.

## 7. Opponent history and behaviour prediction

### 7.1 Snapshot history — `opponent_history.cpp/.hpp`

`OpponentHistory` is owned by `Agent` and is scoped to one game. The default capacity is 256 complete board snapshots. Its main methods are:

- `recordObservation(board, turn)` — records a complete row-major board snapshot.
- `newest(age)` / `snapshots()` — reads retained observations.
- `houseApproachTrends(opponent)` — compares the nearest opponent distance to currently active houses across snapshots and reports approach strength/confidence/risk.
- `getPositionStatistics(position, currentTurn, halfLifeTurns)` — calculates historical occupancy and recency-weighted presence statistics.
- `recordConfirmedMovement()` / `recordConfirmedMovementBatch()` — stores exact movement observations when a caller genuinely has authoritative movement records.

The recency half-life used by prediction defaults to eight stored observations (the history counter is local bookkeeping, not an official server turn number):

\[
w(age) = 2^{-age/8}
\]

### 7.2 Destination prediction — `opponent_predictor.cpp/.hpp`

`predictOpponentBehaviour(board, history, currentTurn, options)` ranks plausible neighbouring destinations for each currently observed opponent group. The predictor combines available signals:

1. Recency-weighted direction frequencies from confirmed source-to-destination movements.
2. Recency-weighted historical occupancy of candidate destination cells.
3. Whether a move would progress toward currently active human houses.
4. Whether a move would progress toward houses that show historical opponent-approach trends.

The default configured weights are direction `0.405`, destination history `0.18`, house progress `0.315`, and house history `0.10`. The predictor only includes signals that are available and renormalises by the sum of available weights. Its `priorityScore` is a heuristic support score, **not a calibrated probability** and not a guarantee of the opponent's next action.

### 7.3 Live protocol limitation: direction evidence is unavailable

The production client does not receive previous opponent `MOV` packets and does not call `recordConfirmedMovement*()` from its live protocol path. It records board snapshots, but does not infer a direction from sparse `UPD` differences. Consequently, direction-prediction code exists, but live direction evidence is not available in this client integration; the direction weight is omitted and the remaining available predictor weights are renormalised.

This distinction matters when interpreting `[NGS_DIAG]` fields such as `direction_evidence_used`, `movement_obs_used`, and `predictor_status`.

### 7.4 How predictions affect search

`predictionSupportForPlan()` in `opponent_search.cpp` matches predicted `(source, destination)` pairs against each movement in an opponent plan. A multi-move plan's support is the average of its per-movement matching support. The response selector uses prediction support to rank likely responses, then separately ranks tactically dangerous responses. Their union is subject to `maxOpponentResponses`.

If prediction is invalid or unavailable (for example, early in a game), the history-aware overload of `searchTurnCandidates()` falls back to tactical response selection rather than disabling the opponent-response search.

## 8. Shared deadline and default search limits

`ngs/src/search_deadline.hpp` defines `SearchDeadline` as a `std::chrono::steady_clock::time_point` and `deadlineReached()`. The same absolute deadline is passed through candidate generation, root ranking and opponent-response search. The loops check it cooperatively and can return partial candidate portfolios or completed root results.

The integrated agent's default `searchBudget` is **1,200 ms**. This is a local decision-processing budget; it is not a promise that every internal operation is preemptible. A single transition, evaluation or sort operation can run to completion after the deadline check that preceded it.

| Setting | Default |
|---|---:|
| Own candidate plan-size quotas | 32 / 48 / 16 / 4 (1 / 2 / 3 / 4 movements) |
| Own maximum movements per plan | 4 |
| Own compound-generation attempts | 1,500 |
| Root candidates ranked | Up to 100 |
| Root candidates sent to response search | Up to 4 |
| Opponent candidate plan-size quotas | 24 / 32 / 12 (1 / 2 / 3 movements) |
| Opponent maximum movements per plan | 3 |
| Opponent compound-generation attempts | 1,000 |
| Unique opponent responses per root | Up to 8 |
| Positive-support prediction response selection cap | Up to 4 |
| Positive tactical-priority response selection cap (`maxAdversarialOpponentResponses`) | Up to 8, subject to the same union cap of 8 |
| Root pre-ranking simulations per candidate | 1 |
| Opponent-response search rounds per shortlisted root candidate | 1 |
| Selected opponent response simulations per root round | Up to 8 (subject to generated responses and deadline) |
| Combined expected / worst-selected-response weights | 0.70 / 0.30 |

These values are configured in `AgentOptions::AgentOptions()` in `ngs/src/agent.cpp` and `OpponentSearchOptions` in `ngs/src/opponent_search.hpp`. They are search-budget controls, not guaranteed counts. Actual counts depend on the board, locally valid generated plans, overlap between response pools and the deadline.

## 9. Important source files and functions — quick reference

| File | Important functions / types | Primary responsibility |
|---|---|---|
| `vvws_cpp_client/client.cpp` | `ClientSocket::readMessage`, `ClientSocket::sendMoves`, `toGameBoardState`, `toProtocolMoves`, `receiveInitialState`, `playConnection`, `runClient` | Protocol handling, board updates, client/server communication. |
| `common/include/vvw/game/types.hpp` | `Position`, `Species`, `Cell`, `Move`, `TurnPlan`, `GameHorizon`, `BoardState` | Changing shared state or movement representation. |
| `common/include/vvw/game/decision_engine.hpp` | `DecisionEngine::onGameStart`, `DecisionEngine::chooseMove` | Changing the algorithm/client interface. |
| `common/include/vvw/game/game_horizon_tracker.hpp` | `GameHorizonTracker::observeUpdate`, `recordOurMoveSent`, `snapshot` | Turn/time accounting. |
| `ngs/src/agent.cpp/.hpp` | `Agent::observeInitialState`, `Agent::chooseMove`, `Agent::makeEmergencyFallback`, `AgentOptions` | Overall decision flow, default limits and fallback behaviour. |
| `ngs/src/ngs_decision_engine.cpp/.hpp` | `NgsDecisionEngine::onGameStart`, both `chooseMove` overloads, `logDecisionDiagnostics` | Adapter between the generic client and NGS; diagnostics. |
| `ngs/src/multi_move_candidate_generator.cpp/.hpp` | `generateMultiMoveCandidates`, internal `buildCoordination`, `scoreSingleMovePriority`, `makeSourceBuckets`, `makeDestinationBuckets` | Per-group strategy assignments, splits, merges and compound-plan generation. |
| `ngs/src/candidate_generator.cpp/.hpp` | `generateSingleMoveCandidates` | Generating one-movement candidates and split-count variants. |
| `ngs/src/movement_rules.cpp/.hpp` | `validateTurnPlan` | Diagnosing invalid movements or plan conflicts. |
| `ngs/src/transition_engine.cpp/.hpp` | `attackerWinProbability`, `applyTurnPlan` | Combat, conversion, aggregation and simulation behaviour. |
| `ngs/src/candidate_ranker.cpp/.hpp` | `rankTurnCandidates` | Root candidate simulation and first-pass ranking. |
| `ngs/src/evaluation.cpp/.hpp` | `evaluatePosition`, internal feature calculations and `effectiveWeightsFor` | Changing the board heuristic or horizon adaptation. |
| `ngs/src/opponent_history.cpp/.hpp` | `OpponentHistory::recordObservation`, `houseApproachTrends`, `getPositionStatistics` | Snapshot retention and historical statistics. |
| `ngs/src/opponent_predictor.cpp/.hpp` | `predictOpponentBehaviour` | Changing the opponent destination support model. |
| `ngs/src/opponent_search.cpp/.hpp` | both `searchTurnCandidates` overloads, internal `searchCore`, `selectOpponentResponses`, `predictionSupportForPlan` | Root search, prediction-supported/tactical-score response selection and final score. |
| `ngs/src/state_adapter.cpp/.hpp` | `adaptBoardState` | Converting another game-state representation to NGS types. |
| `ngs/src/search_deadline.hpp` | `SearchDeadline`, `deadlineReached` | Deadline propagation. |
| `tools/self_play_benchmark/benchmark.py` | Benchmark orchestration and log parsing | Running repeated server/client games and summarising results. |
| `tools/self_play_benchmark/analyze_capture.py` | TCP capture analysis | Analysing captured protocol movement records. |

## 10. Tests and what they cover

The current `vvws_cpp_client/CMakeLists.txt` registers 15 CTest tests when `BUILD_TESTING=ON` (14 C++ unit/contract tests plus one C++ mock-server protocol integration test). The principal source-to-test mapping is:

| Test file | Main area exercised |
|---|---|
| `common/include/vvw/tests/decision_engine_test.cpp` | Shared decision-engine interface contract. |
| `ngs/tests/movement_rules_test.cpp` | Movement legality and wire/population constraints. |
| `ngs/tests/search_deadline_test.cpp` | Cooperative deadline behaviour. |
| `ngs/tests/opponent_history_test.cpp` | Snapshot history and position statistics. |
| `ngs/tests/agent_test.cpp` | Agent orchestration and fallback selection. |
| `ngs/tests/ngs_decision_engine_test.cpp` | NGS adapter integration. |
| `ngs/tests/multi_move_candidate_generator_test.cpp` | Multi-move, split/merge and candidate generation. |
| `ngs/tests/opponent_predictor_test.cpp` | Prediction features and destination ranking. |
| `ngs/tests/opponent_search_test.cpp` | Opponent-response search and scoring. |
| `ngs/tests/opponent_house_history_test.cpp` | Historical house-approach analysis. |
| `ngs/tests/evaluation_test.cpp` | Evaluation features and horizon-aware weights. |
| `ngs/tests/transition_engine_test.cpp` | State transitions and combat simulation. |
| `ngs/tests/state_adapter_test.cpp` | Board conversion and input validation. |
| `ngs/tests/game_horizon_tracker_test.cpp` | Ply/time horizon tracking. |
| `vvws_cpp_client/tests/mock_server_test.cpp` | Production client protocol integration against a local C++ mock server (`cpp_client_protocol`). |

Two additional test source files, `ngs/tests/candidate_generator_test.cpp` and `ngs/tests/candidate_ranker_test.cpp`, are present in the archive but are **not currently compiled or registered by this CMake configuration**. Do not count them as part of the 15 CTest tests. The benchmark directory also has Python unit tests in `tools/self_play_benchmark/tests/`. These cover benchmark parsing and capture-analysis helpers; they do not replace the official game-server benchmark.

Use the root setup README for the exact Windows commands to configure, build and run CTest. A passing unit or mock-server test verifies the code paths covered by that test; it does not by itself prove strategic strength or parity with the official server's stochastic battle outcomes.

## 11. NGS terminology and implementation scope

The agent is **NGS-inspired**, but it is not a literal implementation of the original paper's algorithms or experimental setup. It adopts the nested idea of evaluating our candidate actions against selected opponent responses, and adapts that idea to VvW's group-level movement plans, game transition model, bounded candidate quotas, board evaluator, and snapshot-based opponent-history mechanism.

In particular:

- Candidate actions are complete `TurnPlan` objects, not a per-unit script-assignment portfolio.
- The agent maintains an `OpponentHistory` for each game. It records up to 256 board snapshots and provides recency-weighted destination-cell occupancy statistics and historical trends in the opponent's approach to active houses. The default recency half-life is eight stored observations; this counter is local bookkeeping, not a server-provided turn number.
- `OpponentPredictor` combines the history signals available in the live client: destination-cell occupancy, progress toward currently active houses, and historical house-approach trends. It also contains a direction-frequency component for cases where confirmed source-to-destination movement records are available. The live client does not receive previous opponent `MOV` records and does not infer exact movement directions from sparse `UPD` messages, so direction evidence is unavailable in this integration; unavailable signals are omitted and the remaining weights are renormalised. The resulting support scores are heuristics, not calibrated probabilities.
- `opponent_search.cpp` matches predicted `(source, destination)` pairs against generated opponent plans. It uses positive historical prediction support to prioritize some replies, then supplements them with tactically dangerous replies within a bounded shortlist. Prediction support weights the expected-response score; a separate worst-selected-response score also contributes to the candidate's final score. This is a history-informed response shortlist, not a learned or exhaustive model of the opponent.
- Search evaluates our action followed by a selected opponent response; it does not recursively search an arbitrary number of future turns.
- The VvW board evaluator is implemented in `evaluation.cpp`; it is separate from the evaluation procedure used in the original NGS paper.

The snapshot and prediction mechanisms are described in more detail in [Section 7: Opponent history and behaviour prediction](#7-opponent-history-and-behaviour-prediction). Use the phrase **“NGS-inspired bounded opponent-response search”** when describing this implementation. Avoid claiming that it is the paper's algorithm verbatim.

## 12. Verification evidence and interpretation

### Automated tests

The current `vvws_cpp_client/CMakeLists.txt` registers 15 CTest tests when `BUILD_TESTING=ON`: 14 C++ unit/contract tests and one C++ mock-server protocol integration test. The project also includes Python unit tests for the benchmark tooling, covering orchestration, parsing, and capture-analysis helpers; these tests verify the tooling rather than report game-performance results. Two C++ test source files (`candidate_generator_test.cpp` and `candidate_ranker_test.cpp`) are present in the archive but are not registered by the current CMake configuration and are therefore not included in the registered CTest set.

Unit tests exercise specific contracts and representative cases, including movement validation, state transitions, multi-move generation, strategic target assignments, evaluation features, opponent-history calculations, and response selection. They do not establish strategic superiority or prove that every local simulation outcome matches the official server.

## 13. Implementation scope and limitations

The current agent provides a complete client-to-decision-engine path, bounded multi-movement candidate generation, local state simulation, a heuristic board evaluator, snapshot-based opponent modelling, and bounded opponent-response search. The following limitations are important when interpreting its behaviour:

- Strategic assignments are recomputed from each observed board. Group identities and long-lived objectives are not persisted across turns.
- The consolidation evaluator estimates pair feasibility and travel cost; it does not simulate the full convergence sequence or opponent interference during that sequence.
- Opponent direction prediction is unavailable in the live client because previous opponent `MOV` records are not included in the protocol messages consumed by the client. Available history signals are heuristic support scores, not calibrated probabilities.
- The opponent search examines a bounded subset of generated responses and stops after one selected opponent action. It is not recursive minimax, exhaustive adversarial search, or an implementation of alpha-beta pruning.
- Stochastic battle simulation uses a binomial-survivor assumption. Exact parity with the official server's random combat process has not been established by the tests described here.
- The game-horizon tracker estimates elapsed time and observed ply counts from client-side events; the server does not supply an exact elapsed-time counter or official ply identifier through the messages used here.
- The default evaluation weights and the expected/worst-response blend are heuristic parameters. The repository does not establish that these values are optimally tuned.

## 14. Relationship to the NGS paper

The implementation is **NGS-inspired**, not a literal reproduction of the original algorithm or experimental setup. It adopts the nested idea of evaluating our candidate actions against selected opponent responses, but adapts the representation and search to VvW's group-level movement plans, game transition model, bounded candidate quotas, board evaluator, and available history data.

The main differences are:

- Candidate actions are complete `TurnPlan` objects, not a per-unit script-assignment portfolio.
- Opponent replies are generated and selected using VvW-specific candidate-generation, prediction-support, and tactical-priority heuristics.
- Search evaluates our action followed by a selected opponent response; it does not recursively search an arbitrary number of future turns.
- The VvW board evaluator in `ngs/src/evaluation.cpp` is separate from the evaluation procedure used in the original paper.

Accordingly, the most accurate description is **“NGS-inspired bounded opponent-response search.”**

**Reference:** Rubens O. Moraes, Julian R. H. Mariño, and Levi H. S. Lelis, “Nested-Greedy Search for Adversarial Real-Time Games,” AIIDE 2018.
