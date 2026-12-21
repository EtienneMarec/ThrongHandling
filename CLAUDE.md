# ThrongHandling — working rules

Research project: how many autonomous agents fit in a fixed AI budget per tick at 60 Hz, and what each behavior
layer costs. Detailed plan: `3_Milliers_IA.md` (French, local only, ignored by git). Tried, measured and dropped
ideas: `docs/journal.md`. Measurement protocol: `docs/measurement.md`.

## Language
- Talk to the user in French. Everything in the repo is in English: code, comments, README, docs, commits.

## Simulation
- Fixed step, 60 ticks/s, seeded. The `throng_sim` library has no raylib and no OS-specific code.
- Rendering is never timed with the AI.
- Budget: 4 ms wall time per tick for all AI layers. Always report two numbers: 1 thread and 6 threads
  (the P-core count of the reference machine). An agent count "fits" when the p99 tick time is under budget.
- Scenarios keep a constant agent density: the world grows with the agent count.
- Determinism is a test, not a hope. Steps 2–4 match the naive version's fingerprint every tick; later layers
  match their own single-thread reference; all of them for any thread count.
  - Fingerprint = raw bits of every canonical field, in agent-id order (`core/fingerprint.h`).
  - Randomness only from `core/rng.h`: counter-based on (seed, agent id, tick, stream). No global RNG state.
  - Neighbor sums in ascending id order. One shared math header for every version.
  - No `/fp:fast`, no FMA contraction, no reassociation, no `unordered_*` in the sim, no trigonometry in
    vectorizable loops, no time-based budgets (budgets count work units: node expansions, requests).
- No ready-made AI libraries (Recast/Detour, RVO2, behavior tree engines): reading only. Check the licence of
  every dependency and pin its version.

## Measuring
- Never claim faster without a measurement: Release, AC power, warm-up, several runs, median and p99, machine and
  settings recorded with every number.
- One command rebuilds every result and figure: `python tools/run_all.py`.
- A step is done when its proof exists (test, CSV, figure), not when it compiles.
- Log what was tried and dropped, with numbers, in `docs/journal.md`.
- Verify that a talk or paper exists, and cite it correctly, before citing it in the repo.

## Git
- Small commits, one topic each, short imperative messages. Never a `Co-Authored-By` line or any AI mention.
- Push to origin/main without asking once the tests pass. Never force-push.

## Scope
- Part A first (steps 0–8). Tracks B/C: write the question, metrics and proof first, then wait for approval.
- HPA* (step 5) and RVO (step 6) are kept, after A*/flow fields and separation/ORCA.
- Out of scope: 3D, animation, nice graphics, multiplayer, sound, menus, editor, full engine.
- On a real choice, propose one or two options with a recommendation; the user decides.
