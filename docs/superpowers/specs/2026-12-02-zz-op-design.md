# ZZ-OP refocus: design

Date: 2026-12-02. Branch: `zz-op`.

## Intent

The user has moved from ZZ-CT to ZZ-OP (EO Cross, ZZ F2L, OCLL/OLL then
PLL). v-cube is shaped around ZZ-CT: a TSLE mode, F2L − 1 variants, 2-look
sets. This change removes what only ZZ-CT needed, and makes the Library,
Alg Lab and fingertricks good at what OP last-layer algs actually use:
rotations, wide moves, slices, and notation exactly as the user writes it
(R2 vs R2', R3 vs R'). It also fixes AUF/y handling, which today disagrees
between screens.

Success: the user's own algs (a Ub perm with R3, a Ua perm, `x R2 F R F' R
U2 r' U r U2 x'`, `r' D' F r U' r' F' D r2 U r' U' r' F r F'`) show,
check and plan the way the user turns them, and the app has nothing left
that only made sense for ZZ-CT.

## Goals

1. Default key binds for S and E.
2. Notation kept as written: half-turn direction and over-rotated turns
   (R3, R3') are kept, shown, stored and used by fingertricks.
3. Library and Alg Lab show each case from the side the selected alg
   starts from, update live as the selection changes, and agree with
   each other and with Learn/Drill.
4. Fingertricks: a fuller catalogue, rotations done by one hand, full
   slice and wide coverage, the half-turn direction shown in plans.
5. Alg Lab defaults that favour rotations, wide moves and slices, plus a
   "respell for hands" pass.
6. TSLE removed. F2L mode's method dropdown replaced by an EO toggle.
7. Untimed EO Cross and F2L get a Virtual / Physical switch.
8. Built-in alg sets: OCLL, OLL, PLL only.
9. Docs, README, help and shortcuts updated for ZZ-OP.

## Non-goals

- No new solving method support beyond ZZ-OP and plain CFOP F2L (EO off).
- No change to the timer, sessions, cstimer import/export, Today's
  structure, or the solver.
- The generator search (IDA*, pattern databases) is not rewritten to
  search with rotations; rotations come from the respell pass.
- Removing the user's existing 2-look sets from their library.

## Anti-goals

- An alg the user typed must never be silently rewritten (R3 → R',
  R2' → R2, a prepended "(U2)") in storage or display.
- Library and Alg Lab must never show a case picture and an AUF that
  refer to two different orientations.
- Losing the user's ZZ F2L or CFOP F2L history in the migration.

## Constraints

- Qt 6 Widgets, C++23. Layering: `cube` (std only) < `train` (no Qt) <
  `io` (QtCore) < `app`. The `layering` ctest enforces it.
- CI: warnings as errors, clang-format 21.1.8, ASan/UBSan preset, GUI
  tests offscreen.
- Every key is in the table in `src/app/help_text.cpp`. `docs/keys.md` is
  regenerated from it (`VCUBE_WRITE_DOCS=1 ctest --preset debug -R
  '^gui$'`), never edited by hand.
- New test files go into `tests/CMakeLists.txt` by hand.
- Commits: one change per commit, single-line conventional title, no body,
  authored as James Mallette, no Claude attribution anywhere.
- The data files are versioned JSON (`docs/file-formats.md`). A daily
  backup already exists (`src/io/backup.cpp`).

## Approaches considered

1. **Removals first, then foundations (chosen).** Remove TSLE/F2L − 1 and
   the extra sets first, then the notation model, the shared AUF reference,
   fingertricks, respell and presets, then physical untimed, keys and
   docs. Deleting about 1,100 lines before the `Move` change means fewer
   callers to adapt, and each phase builds on the last.
2. **Foundations first.** Fixes the day-to-day annoyances (Ub R3, Ua AUF)
   soonest, but means adapting TSLE/F2L − 1 code to the new notation only
   to delete it.
3. **Separate PRs straight to `main` per phase.** Easier review, but
   against the user's "one new branch", and `main` would carry half the
   refocus in between.

The user picked 1. Everything lands on `zz-op`. Each phase ends green
(build, ctest including `layering` and `gui`, no warnings).

## Design, by phase

### Phase 1: removals, EO toggle, default sets

**TSLE.** Delete the mode entirely: `src/train/tsle.*`,
`src/app/tsle_page.*`, `tests/test_tsle.cpp`, and its entries in
`mode_table`, `main_window`, `today_page`/`today.cpp`, `ui_state`,
`help_text`, `scramble_source`, `drill_settings_tab`, `lab_test_panel`,
`practice_flow`, `practice.hpp`, `practice_store`, `app_data`, CMake lists
and docs. With 10 modes left, the mode shortcuts are `Ctrl+0`…`Ctrl+9` and
`Ctrl+-` is unbound.

**F2L EO toggle.** Replace `F2LMethod` (4 values) and the method dropdown
with an "EO" check box in F2L mode's option bar, on by default.
- EO on = today's ZZ F2L (`"zz"`): EO and the EO Cross done at the start.
- EO off = today's CFOP F2L (`"cfop"`): the cross only.
- `lastSlot` / F2L − 1 is removed from `F2LConfig` and from everything
  that reads it (`f2l.cpp`, `f2l_search`, `move_count` if it refers to it).
- The two settings are fully separate, independently recorded modes:
  Learn's pair cards, Untimed's solves and Timed's solves are each kept
  per EO setting. Timed keys already carry the method
  (`"virtual/zz"`, `"physical/cfop"`). Untimed (`learn`) and the cards
  must gain the same split; today Untimed uses one `"whole"` group for
  every method.
- The saved setting `practice/f2l/method` becomes a boolean
  `practice/f2l/eo`. "zz", "zz-1" or missing → true; "cfop" or "cfop-1"
  → false.

**Data migration** (bump the practice file version):
- `tsle.json` is no longer read or written. It's left on disk, and the
  backup keeps it too.
- `f2l.json`: timed `*/zz` stays the EO-on record and `*/cfop` the EO-off
  record. `*/zz-1` and `*/cfop-1` are dropped.
- Existing Untimed `"whole"` solves and the existing pair cards become
  EO-on's. (Checked against the user's real data on 2026-12-02: `f2l.json`
  holds 166 pair cards and no Timed or Untimed solves, so dropping
  `zz-1`/`cfop-1` loses nothing of theirs. For other installs, the backup
  taken before migration keeps the dropped records.)
- Anything else that names TSLE (Today history rows, drill settings)
  is dropped when read.

**Default alg sets.** The built-ins become OCLL, OLL and PLL, in that
order (`library.cpp`'s `order` list, `resources/algsets/`). Add
`resources/algsets/ocll.json`: the 7 OCLL cases, case definitions only,
like the others, with AUF before and after. Remove `2look-oll.json` and
`2look-pll.json` from the resources and the built-in list. A user's
already installed 2-look sets stay in their library as ordinary
(non-built-in) sets. `restoreBuiltin` / `missingBuiltins` offer only the
three. New installs get only the three.

### Phase 2: notation kept as written

The `Move` model (`src/cube/move.hpp`) records how a move was written:
- R, R2, R3 are clockwise one, two and three quarter turns. R', R2', R3'
  are counterclockwise.
- *Builder's call on representation.* The current `amount` (effect: 1, 2
  or 3 = R, R2, R') stays. `quarters` becomes a signed "as written" count
  (e.g. +2 R2, −2 R2', +3 R3, −3 R3'; 0 still means "the fewest, written
  plainly"). Any equivalent representation is fine if it meets the rules
  below.

Rules:
- **Effect operations ignore spelling:** applying to a cube, `fitAlg`,
  `checkAlg`, `matchCase`, `htmCount`/`moveCounts`, case matching, search
  and duplicate detection in the Library (R2 and R2' algs that are
  otherwise the same are duplicates).
- **`simplify()`** merges by effect. A merged move has the fewest turns,
  as today. An unmerged move keeps its spelling.
- **`toString()`** writes the move as written: R2', R3, R3'.
- **The parser** reads R2' and R'2 as one spelling, distinct from R2, and R3 and
  R3' (and larger counts, as now).
- **`invert()`** flips the sign: R2 ↔ R2', R3 ↔ R3'.
- **Mirroring** flips direction as it does for quarter turns.
- **`fixedFrame`** keeps each move's spelling.
- **`operator==`** on `Move`: *builder's call*. Whichever way it's
  defined, every effect-level comparison above must ignore spelling, and
  the fingertrick planner and text output must see it.
- Storage: alg text is already stored as typed (`cleanAlgText`). Nothing
  may round-trip an alg through parse → `toString` and store the result
  in place of the user's text.

Display: `alg_html.cpp` (the per-move rendering) and every alg shown in
Library, Alg Lab, Learn, Drill and the check text show the written
spelling.

Generated algs (Alg Lab) are written in the direction their best grip
plan turned each half turn (see phase 4). Until phase 4 lands they are
written as today.

### Phase 3: one AUF reference, per selected alg

Today the Library's picture is the case turned for the *main* alg
(`displayOrientation`, one per case in `CaseAnalysis`), while the
"Check" text fits each alg against the case *as stored*. So the user's Ua
alg shows a correct picture but "(U2) …, 13 moves". The Alg Lab shows the
case as stored and prepends the AUF to the alg (`alglab_common.cpp`
`withAufs`).

New behaviour:
- A single `train/` function gives "the case as seen from where this alg
  starts": the stored state with the alg's needed AUF before it and its
  leading y rotations (and leading U turns when the set allows an AUF
  before) applied. Leading x/z stay in the alg, as now. This generalises
  today's `displayOrientation` to any alg, not just the main one.
- **Library:** the case picture follows the selected alg and updates
  live as the selection changes. With nothing selected it follows the
  main alg (as now). The selected alg's check text never shows a
  leading AUF ("13 moves"). Every other alg's check text shows its AUF
  *relative to the picture on screen*.
- **Alg Lab:** the same. The case picture follows the selected candidate
  or saved alg, and no "(U2)" is prepended to the alg the picture
  matches. The lab's test panel already uses `displayOrientation`; it
  switches to the shared function.
- **Learn and Drill:** they keep their random AUFs (`withRandomAufs`).
  Any alg they reveal or hint at writes its AUF relative to the same
  reference: the case as the alg being shown sees it.
- **How the alg text looks** (user's choice): the typed text is always
  shown in full. The leading part the picture already applied (y
  rotations, U turns) is shown greyed, e.g. `[y'] R U' R' U …   13 moves`,
  never stripped. This replaces today's stripped "Shown as the main alg
  starts: …" text wherever it appears (Library, Learn's reveal in
  `reduction.cpp` `algsFor`, the family view).
- **AUFs on other algs** are a separate annotation, `(U2) R U R' …`. They
  are never merged into U turns the user typed: `withAufs` /
  `withAufBefore` no longer join them, so a typed `U (R U' R')` is never
  shown as `U2 (R U' R')`.
- **Learn and Drill reveals** stay relative to the cube on screen, its
  random AUF included, as `algsFor` does now, with the two display rules
  above.
- *Builder's call:* whether `CaseAnalysis` stores one display state per
  passing alg or computes it on selection. There are at most 4 U × 4 y
  orientations to try.

Done means: the user's Ua shows the same picture and "13 moves" in Library
and Alg Lab. Selecting a second alg with a different AUF turns the picture
in both. A test covers an alg needing each of no AUF, U, U' and U2, and one
starting with y.

### Phase 4: fingertricks

The model is `src/train/grips.*` (catalogue `standardGripModel`,
`planGrips` DP). Each hand's grip is −2…+2 (far down … far up). A trick
turns one move from some grips and may move that hand's grip by `turn`.

**Rotations by one hand.** Replace the single `reset` flag with per-hand
behaviour: a trick says, for each hand, whether its grip is kept-and-
turned by `turn`, or the hand lets go and regrips home. Add:
- x: right wrist (right grip +1, left regrips home). x': right wrist −1.
  A left-wrist version of each (left grip moves as for L'/L, right
  regrips).
- x2: right wrist ±2 (directed, see below).
- y and y': a one-hand push/pull version where that is a real
  fingertrick (*builder's call* on the set, with sensible costs), plus
  the existing two-hand regrip.
- z and z': two-hand regrip stays. Add one-hand versions only if a
  standard trick exists (*builder's call*).
- The existing "both hands regrip" rotation tricks stay as a fallback.

Done means: `x R2 F R F' R U2 r' U r U2 x'` plans the first x as a right
wrist turn, home → up, with no "both hands regrip".

**Missing tricks.** Walk the catalogue move by move and add the
standard ones missing. At minimum: F' by right index push with the right
thumb down (the first F' of `r' D' F r U' r' F' D r2 U r' U' r' F r F'`
must be able to use it). *Builder's call* on the rest, checked against a
set of well-known algs (the user's four above, standard OLL/PLL algs).

**Slices and wide moves.** Every slice and wide move gets tricks in both
directions and as a half turn:
- M, M', M2: from either hand, including thumb-up grips.
- S, S', S2 and E, E', E2: index and ring tricks.
- u, d, f, b, l (with r already there): as their outer face with wide
  costs, where the hand position is the same.

**Direction of half and over-rotated turns.** Half-turn tricks are
directed: R2 is the thumb-up (+2) trick, R2' the thumb-down (−2) trick,
for every layer and rotation with a wrist turn (R, L, r, l, x). For
finger tricks with no wrist turn (U2 double flick and the like), *builder's
call*: R2/R2' each map to the natural direction for that finger (a right
double flick is U2, a left double flick U2'). R3/R3' are their own
catalogue entries (e.g. R3 = right wrist +3 or wrist plus regrip,
*builder's call* on what's realistic) and never fall back to the R'
tricks. A written plain-fewest move (R2 written "R2") is clockwise, per the
strict notation the user chose.

**Plans show the direction** in the plan view (`grip_view`) and in
`gripPlanText`.

**Generated algs are spelled from their plan:** after the Alg Lab ranks a
generated alg, each half turn is written R2 or R2' as its best plan turns
it. (A generated alg doesn't come with a spelling, so this is choosing
one, not rewriting the user's.)

The user's grip profile file format (`alglab_store`, `GripProfileDialog`)
gains whatever fields the per-hand rotation behaviour needs, with old
profiles read as today ("both regrip").

**Upgrading saved profiles** (my call). Built-in profiles are copied into
`alglab.json` with their full trick lists, so a new catalogue wouldn't
reach an existing file on its own. On loading an older `alglab.json`
(bump its version):
- a saved profile whose name and content equal the *previous* shipped
  built-in exactly is replaced by the new built-in;
- an edited one is kept as is, and the Alg Lab shows a one-time note
  offering "Restore the built-in profiles".

The saved move set gets the same treatment: if it equals the old default
"U, R, F", it becomes the new default. (The user has no `alglab.json` yet,
so they get the new built-ins directly. The migration is for correctness
on other installs.)

### Phase 5: respell pass and Alg Lab defaults

**Respell for hands.** A `train/` function that takes an alg and returns
the spelling with the lowest grip cost that turns the cube identically. A
DP over the 24 cube orientations: at each layer turn it may
- turn it as written;
- turn the opposite wide layer instead (R ↔ l, U ↔ d, …), which turns the
  frame;
- put a rotation (x, x', x2, y, y', y2, z, z', z2) before it.

Each choice is renamed into the current frame and priced by `planGrips`.
It may end in any orientation (the alg solves the case up to rotation,
as `fitAlg` already allows; *builder's call* whether to add a closing
rotation for display). It is
- run on every generated candidate in the Alg Lab (shown as the
  candidate's text, with its original length still reported in move
  counts), and
- offered as a "Respell for hands" action on any alg in the Alg Lab and
  Library. That action proposes a new alg. It never replaces the user's
  text without their action.

*Builder's call:* slice substitutions (R L' ↔ M' x) in the pass, or not.

**Generator presets.** Add <R, U, r>, <R, U, M>, <R, U, r, M>, <R, U, F,
S> and <R, U, r, M, S> to `builtinMoveSets()`. <R, U, r, M> becomes the
default move set (`alglab_page.cpp`'s `saved::lab("moveSet", ...)`
default).

**Profile.** Retune "Two-handed grips" (the default profile) so that wide
moves, M, S and the new one-hand rotations cost what they feel like, not
more than equivalent face-turn sequences. *Builder's call* on the numbers;
check that the user's `x R2 F R F' …` and `r' D' F r …` algs rank at or
near the top of their cases among same-length candidates. The other two
built-in profiles stay, with S/E/wide/rotation costs reviewed for sense.

### Phase 6: physical untimed, keys, docs

**Physical untimed.** EO Cross and F2L's Untimed tabs get the
Virtual / Physical switch the Timed tab has (one saved
`practice/<mode>/physical` setting already exists per mode; the switch
now shows on both tabs).
- On Physical: show a scramble in the chosen hold. The user solves the
  step on their cube and presses Space when done.
- Then show the solutions: EO Cross's optimal solutions for the chosen
  step, and F2L's searched best route through the pairs, the same panel
  the virtual Untimed result shows.
- The attempt counts toward Today's activity but records no move-count
  stats. *Builder's call* on whether that's an entry with no moves in the
  untimed list or a separate counter. It must not skew virtual Untimed
  stats. Physical untimed is recorded separately from virtual (like
  Timed's `virtual/`, `physical/` keys) and per F2L EO setting.

**S and E keys.** Add to `Keymap::defaultLayout()` (`src/app/keymap.cpp`)
and the keys table in `help_text.cpp`:

| Move | Key |
| --- | --- |
| S  | Y |
| S' | T |
| E  | X |
| E' | . (period) |

Shift on these keys stays unbound. Existing saved keymaps: *builder's
call* whether the new defaults are added to a saved keymap when those keys
are free in it, or only to new/reset keymaps. Never overwrite a user's
binding.

**Docs.**
- README's mode table and text, `docs/user-guide.md` and
  `docs/file-formats.md` are rewritten for ZZ-OP: no TSLE, no F2L − 1,
  the EO toggle, OCLL/OLL/PLL, notation as written, physical untimed.
- `docs/keys.md` is regenerated.
- `docs/building.md`'s TSLE references are removed.

## What's left to the builder

Everything marked *builder's call* above, plus:
- exact trick costs and the full added trick list (checked against real
  algs, as described);
- the internal shape of the shared "case seen from this alg" function and
  where `CaseAnalysis` caches it;
- the practice file version number and the code path for migration;
- splitting each phase into commits (one change per commit).
