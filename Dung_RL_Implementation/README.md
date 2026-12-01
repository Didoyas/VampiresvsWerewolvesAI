# Vampires vs Werewolves: RL agent (PPO)

This folder contains:
- `main.py`: the client that connects to the course game server and plays.
- `train.py`: the reinforcement learning pipeline (behavioural cloning, then PPO, then optional self-play) that produced `best.pt`.
- `best.pt`: the trained model, so you can play without training first.

All commands below are run **from this folder** (`Dung_RL_Implementation/`).

---

## 1. Setup

You need Python 3.11 or newer.

```bash
pip install -r requirements.txt
```

This installs `torch`, `numpy`, `gymnasium` and `pytest`. The game client only needs `torch` and `numpy` to use the model. Without them it still plays, using the rule-based heuristic.

Check that everything works:

```bash
python -m pytest -q
```

Expected result: `314 passed, 8 skipped`. The skipped tests need the course's `.xml` maps (`bigtest.xml`, `testmap2.xml`, ...), which are not included here.

---

## 2. Play a game against the course server

1. Start the course server (`VampiresVSWerewolvesGameServer.exe`). It reads its port and map from `VampiresVSWerewolvesGameServer.exe.config`.
2. In one terminal, start the first player (Vampires, because it connects first):

   ```bash
   python main.py 127.0.0.1 5555
   ```

3. In a second terminal, run the same command again for the second player (Werewolves).

The server IP and port are always the **last two arguments**. The client loads `best.pt` from the folder that contains `main.py`. You do not need a `--checkpoint` flag.

You should see:

```
[policy] ...\best.pt (trained to step 501760) ready in 0.02s
[game 1] 20x20 as vampires, 6 houses
[game 1] over; waiting for the next one
server said BYE
```

Other options:

```bash
python main.py --no-policy 127.0.0.1 5555               # heuristic only, no network
python main.py --checkpoint other.pt 127.0.0.1 5555     # a different model file
```

The client writes its logs to stderr, so protocol traffic and logs never mix.

### Check without the real server

```bash
python tools/package_submission.py --checkpoint best.pt --out submission_check
```

This copies the runtime files into `submission_check/`, starts a small mock server that speaks the assignment protocol, runs `main.py` against it as a separate process, and checks that legal moves come back in time. It ends with `READY`.

---

## 3. Train the model

### Quick test of the training pipeline (about 1 minute on CPU)

```bash
python train.py --preset smoke --output runs/smoke
```

This uses a tiny network and 2,000 steps. It only checks that the pipeline runs. The result is not a good player.

### Full training runs

Without self-play:

```bash
python train.py --workers 6 --parallel-envs 12 --steps-per-env 128 --distill-iterations 150 --total-steps 2000000 --output runs/default
```

With self-play (this produced `best.pt`):

```bash
python train.py --preset selfplay --workers 6 --parallel-envs 12 --steps-per-env 128 --distill-iterations 150 --total-steps 1300000 --output runs/selfplay
```

- Set `--workers` to about the number of CPU cores. `python tools/bench_workers.py` measures the fastest value for your machine.
- Self-play is about 2 times slower per step than training without it.
- Each run writes `checkpoint.pt` (weights, optimiser and step count), `best.pt` (the best evaluated weights) and a log into its `--output` folder.

Continue a stopped run:

```bash
python train.py --resume --output runs/selfplay
```

Start a new run from existing weights (for example the shipped `best.pt`):

```bash
python train.py --init-from best.pt --output runs/next
```

### Evaluate and inspect a model

```bash
python tools/evaluate_model.py --checkpoint best.pt --split test --maps 60    # paired games against the heuristic on held-out maps
python tools/match.py --a heuristic --b naive --maps 25                       # series between two scripted agents
python tools/record_game.py --checkpoint best.pt --out game.json              # record one game move by move
python tools/record_game.py --checkpoint best.pt --map path/to/map.xml --out game.json   # same, on a course map
```

---

## 4. How the agent works

### 4.1 Action space: choosing among candidate turns

A turn in this game is a compound action: any subset of our groups can move, each wholly or in part. This is too large to output directly. So the same generator the heuristic uses (`vvw/candidates.py`) proposes up to **16 legal turns**, and the network chooses one of them. The candidates are shuffled before the network sees them, so it cannot learn "always pick the first one".

### 4.2 Network: fully convolutional, one set of weights for every map size

`vvw/network.py`, `PolicyValueNet`, 78,210 parameters:

- **Input:** 5 board planes (`vvw/features.py`) of size H x W.
- **Trunk:** a 3x3 conv stem, then 4 residual blocks (3x3 conv, GroupNorm, ReLU, skip connection), all with **zero padding** (`padding = kernel // 2`), so every layer keeps the board size.
- **Pooling:** global average pooling turns the H x W feature map into a fixed-size vector.
- **Heads:** 5 whole-board scalars (populations, lead, turns left) are added to this vector. The policy head scores each candidate turn from (board embedding + 10 candidate features). The value head estimates the state value.

A convolution uses the **same weights at every position** (parameter sharing), and zero padding keeps the output the same size as the input. So the trunk works on any H x W. Global pooling then gives a fixed-size output whatever the board size. This is why one model plays every map from 10x10 to 50x50 without retraining or resizing.

### 4.3 Training (`train.py`)

1. **Behavioural cloning (warm start).** The network learns, with cross-entropy, to predict which candidate the heuristic would choose. This gives PPO a starting policy that already plays at about the heuristic's level.
2. **PPO.** Written out in `train.py`, not imported from an RL library:
   - clipped objective (clip 0.2);
   - GAE (lambda 0.95, gamma 0.997);
   - entropy bonus;
   - Huber value loss;
   - a curriculum from 10-20 boards up to the full 10-50 range;
   - reward shaping that decays to zero, so the final policy optimises the real win condition.
3. **Self-play (`--preset selfplay`).** Snapshots of the learner join the opponent pool, but only after an evaluation has promoted them. The heuristic keeps 40% of the pool, so training always has a fixed reference opponent.

### 4.4 Fallback chain in `main.py`

**policy, then heuristic, then naive, then one legal move.** If the model file is missing, torch is missing, the policy raises an error, or it proposes an illegal turn, the heuristic plays that turn. With less than 0.5 s left, the policy is skipped. The client always answers within the 2 s server limit.

The heuristic (`vvw/agents/heuristic.py`) is a one-ply greedy search. It builds turns with a beam search over per-group intents (convert, split, attack, regroup, retreat, advance) and scores them with a linear evaluation function (`vvw/evaluate.py`). Distance is Chebyshev distance, so no pathfinding or graph library is used.

---

## 5. Paper used for ideas

> Chang Chia-Wei, "Size-Generalizable Reinforcement Learning for m,n,k-Games Using Fully Convolutional Networks", Preprints.org, 15 April 2026 (not peer reviewed). doi:10.20944/preprints202604.1103.v1. https://www.preprints.org/manuscript/202604.1103

The paper trains a fully convolutional DQN (FCN-DQN) on 3x3 m,n,k-games and tests it on larger boards without retraining.

**What we took from it:**
- **The main idea:** a CNN with **zero padding** can adapt to **any board size**, because convolution **shares its parameters** over all positions. The number of weights does not depend on the board size. Our maps go from 10x10 to 50x50, so we need exactly this property (section 4.2).
- **Residual connections** in the convolutional trunk, for stable gradients.
- **Huber loss**, used here for the PPO value head.
- **Self-play** as a training method.
- **Rotation and reflection augmentation** (`vvw/augment.py`). We implemented and tested it. It has no effect here, because our global average pooling already makes the network invariant to rotations and reflections. It is kept in the code but switched off.

**What we did differently, and why:**
- We use **PPO (actor-critic)**, not Double DQN with a replay buffer and a target network.
- The paper outputs one Q-value per cell (H x W), because its action is "place one mark". Our action is a compound turn that moves several groups, which a per-cell map cannot express. So we pool the feature map and score candidate turns with small fully connected heads.
- Our win condition is global (who has more creatures on the whole board), so we add whole-board scalars after the pooling.

More details: `docs/paper_notes.md`.

---

## 6. Results

120 games on 60 held-out test maps, paired on the same maps, both species, all against the heuristic:

| Agent | W | L | D | Normalised margin | Outcome |
|---|---|---|---|---|---|
| heuristic vs itself | 12 | 11 | 97 | +0.002 | +0.008 |
| PPO, no self-play | 48 | 68 | 4 | -0.064 | -0.167 |
| **PPO + self-play (`best.pt`)** | 27 | 20 | 73 | **+0.042** | **+0.058** |

The self-play model is clearly better than the model trained without self-play. Against the heuristic, it is ahead in every column, but the confidence interval still includes zero (+0.040 +/- 0.104). So it is **at the level of the heuristic, not proven better**.

Decision time per turn (server limit 2 s): policy 8-28 ms, heuristic 1-3 ms. The slowest turn we measured was 61 ms.

---

## 7. Files

| File | Content |
|---|---|
| `main.py` | Game client: arguments, game loop, END/BYE, per-turn deadline, fallback chain |
| `train.py` | Behavioural cloning, PPO, self-play, evaluation, checkpoints |
| `config.py` | All settings, and the `default` / `selfplay` / `smoke` presets |
| `best.pt` | Trained model (PPO + self-play, step 501,760) |
| `vvw/protocol.py` | Binary protocol: reading frames, decoding, sending MOV |
| `vvw/state.py`, `vvw/rules.py`, `vvw/simulator.py` | Board, move legality, combat rules, applying a turn |
| `vvw/evaluate.py` | Board scoring used by the heuristic |
| `vvw/candidates.py` | Generates the candidate turns |
| `vvw/features.py` | Board to network input, and candidate features |
| `vvw/network.py` | The fully convolutional policy-value network |
| `vvw/augment.py` | Rotation/reflection augmentation (from the paper, switched off) |
| `vvw/env.py`, `vvw/vecenv.py` | Gymnasium environment and multiprocess pool, for training only |
| `vvw/mapgen.py`, `vvw/maps.py` | Random fair maps (train / validation / test seeds) and reading `.xml` maps |
| `vvw/agents/` | `policy.py` (the network as an agent), `heuristic.py`, `naive.py`, `random_legal.py`, `aggressive.py` |
| `tools/` | Packaging check, evaluation, matches, game recording, worker benchmark, server probes |
| `tests/` | 322 tests (8 need the course maps), including a full game over a real socket |
| `docs/` | Notes on the paper, open rule questions, and recorded server probes used by tests |

---

## 8. Course rules

The assignment forbids libraries that implement AI, trees or graphs. Deep learning libraries were allowed.
- PPO (rollouts, GAE, clipped objective, update loop) is written in `train.py`, not imported.
- The heuristic's beam search is our own code.
- No tree or graph library is used.
- `torch` and `numpy` are used only for the neural network. `gymnasium` is used only for the training environment and is not needed to play.
