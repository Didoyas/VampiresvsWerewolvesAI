# What the FCN-DQN paper contributed

Chang Chia-Wei, "Size-Generalizable Reinforcement Learning for m,n,k-Games
Using Fully Convolutional Networks", Preprints.org, 15 April 2026,
doi:10.20944/preprints202604.1103.v1. Not peer reviewed.

The paper trains a fully convolutional DQN on 3x3 tic-tac-toe and tests it
zero-shot on boards up to 6x6. Its architecture is four 3x3 conv layers
(64-128-128-64) with zero padding, a 1x1 output conv producing an H x W Q-map,
no fully connected layers anywhere, trained with Double DQN, Huber loss,
epsilon-greedy and experience replay, plus rotation and reflection
augmentation.

## Adopted

**Huber loss on the value head** (`train.py::update`). Returns here are
dominated by the terminal +/-1, so a value head that is badly wrong early
produces large residuals that a squared loss turns into outsized gradients.
Cheap, standard, no measurement needed to justify it.

## Tried and rejected, with the measurement

**Max pooling beside average pooling.** Not from the paper directly, but
prompted by it: the paper keeps full spatial resolution to its output, while
our trunk collapses to a vector, and average pooling alone reports mean
density -- which cannot distinguish one large stack from the same creatures
spread thin, a distinction the 1.5x threshold cares about. Implemented behind
`PolicyValueNet(max_pool=...)` and measured on two seeds: last-three
warm-start accuracy went 0.390 to 0.394, and 0.448 to 0.450. That is noise.

It also costs something real. The logit difference under reflection rose from
about 1e-4 to about 2e-2, roughly two hundred times worse, because max takes
the single largest activation and that can be a padding-edge artefact -- so
unlike averaging it does notice where the board sits inside its padding. No
measurable gain, and it breaks the invariance described below, so it is off.

**Rotation and reflection augmentation is a no-op here.** This looked like the
paper's most transferable idea, so it was implemented
(`vvw/augment.py`, 31 tests) and A/B tested on identical seeds. Accuracies
across five blocks: 0.256 / 0.569 / 0.344 / 0.494 / 0.331 without it, and
0.256 / 0.562 / 0.344 / 0.494 / 0.331 with it.

The reason is structural. `PolicyValueNet` reduces its trunk with a global
pool, and a global pool over spatial positions is invariant to any permutation
of them -- rotations and reflections included. Measured directly: reflecting
the board changes the pooled embedding by about 1e-5 and the policy logits by
about 1e-7, which is floating-point noise.

**This architecture therefore gets the game's symmetry for free, by
construction, where the paper buys it with four to eight times the data.** The
module stays in the tree, switched off, because it stops being a no-op the
moment any head reads spatial positions instead of a pooled summary.

## Not applicable

- **The H x W Q-map output.** The paper's action is placing one mark in one
  cell, so one Q-value per cell is the whole action space. A turn here is a
  compound action -- any subset of groups, each moving wholly or in part -- and
  no per-cell map can express it.
- **Double DQN and the target network.** We use PPO, not Q-learning.
- **Its 1x1 residual projection of the input.** `ConvBlock` already carries a
  residual path with normalisation, which addresses the same gradient-flow
  problem.
- **Its headline result**, 94.7% on the training board degrading to 64-78% on
  larger ones. Trained on 3x3 and tested to 6x6, against a random opponent, in
  a game with no populations, no stochastic combat and no move cap. It says
  nothing about 10x10 to 50x50 here, and the report should not cite it as if
  it did.

## The finding worth taking seriously

The paper's own negative result is more useful to us than its positive one.
Performance holds up across board sizes while the win condition stays local
(fixed k, average 96.1%), and drops about 19 points when the win condition
becomes global (k = m, average 77.3%). The authors read this as evidence for
their local-pattern assumption; read the other way, it is evidence that a
purely local, purely spatial architecture degrades when the objective is
global.

Our objective is entirely global: who has more creatures on the whole board.
That is why `vvw/features.py` concatenates absolute populations and the lead
as scalars at the head, instead of trusting the convolutional trunk to carry
them -- a global pool would otherwise discard exactly the quantity the game is
scored on. The paper's data supports that decision.
