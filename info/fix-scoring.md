# Fix Scoring — from sight pairs to a position estimate

**Status: DRAFT for discussion (revision 2).** Tagging in this draft:
**[decided]** marks choices the user has made; **[open]** marks gaps filled
or changes proposed during drafting, each with a recommendation, to be
confirmed or overruled in review before implementation.

Consumes reduced observations (the `observation_t` chain, ending at
`ZENITH_ANGLE_COMPUTED`) and produces a position estimate, a data-derived
accuracy figure, per-sight verdicts, and the fix display. Replaces the
linearized least-squares batch solve in `sight-reduction.md` as the way a
batch of sights becomes a fix (see "Impact on other docs").

## Premise

**[decided]** The device rewards **many sights**: many bodies, bodies in
proximity of each other (shooting Pollux? take Castor while at it), and
repeated sights of the same body (the Moon again at the end of the session,
another shot at Vega). Every pair of sights is a candidate two-body fix, so
`n` sights give `n(n−1)/2` pairs.

Many of those pairs will be badly conditioned, and some sights will be plain
blunders (wrong limb, misread drum, wrong body). The mechanism must therefore
be **inlier/outlier aware** and **robust under excessive noise**.

*Why not a fixed RANSAC threshold:* a design example is a first fix after a
week of storm with no sights — sea state still atrocious, sights all over
the place. A fixed tight threshold (say 10 nm) can shrink the inlier set to
two pairs that happen to agree, giving both a skewed position and a falsely
small accuracy figure. A fixed loose threshold (say 100 nm) lets a single
blunder drag an otherwise tight grouping. The mechanism below therefore uses
a very coarse fixed radius only for gross separation (step 1), and a
**data-derived** radius (median neighbour distance) for the actual estimate
(step 2).

## Terminology

The word *intercept* is reserved for its meaning in `sight-reduction.md`
(Ho − Hc). This file uses:

| Term | Meaning |
|---|---|
| **sight** | one reduced observation: body, time, zenith distance |
| **pair** | an unordered combination of two distinct sights |
| **candidate point** | one of the (up to) two points where the circles of equal altitude of a pair intersect; a unit vector (a *Location*, per the project naming convention) |
| **twin** | the other candidate point of the same pair |
| **pool** | the candidate points accepted by step 1 (the step-1 inliers); fixed membership from then on |
| **CEP-inliers** | the pool points used in the average of a given step-2 iteration |
| **median neighbour distance** | for one pool point: the median of its distances to all other pool points |

Units: all angles are radians internally (project convention). On the unit
sphere a great-circle angle of 1′ equals 1 nm, so a distance in nm is
`angle × (180 × 60 / π)`. Distance thresholds given in nm below are
converted to radians (or chord, see below) once, as named constants.

**[decided]** Distances used only for **ranking/sorting** may be the
Euclidean chord `|p − q|` between unit vectors, since chord = 2·sin(θ/2)
is strictly increasing in the angle θ on [0, π], so rankings are identical.
Any chord value **compared against a threshold** must use the threshold
converted to chord (`2·sin(θ/2)`), and any value **shown to the navigator**
must be a great-circle distance.

**[decided]** Great-circle angle between unit vectors is computed as
`atan2(|a × b|, a · b)`, never `acos(a · b)` — acos loses precision badly at
small angles, which is exactly where step 2 and step 3 work.

## Constants

| Name | Value | Status |
|---|---|---|
| `MIN_BODY_SEPARATION` | 20° (central angle between the two bodies) | **[decided]** |
| `MIN_AZIMUTH_DIFFERENCE` | 20° | **[decided]** |
| `MAX_AZIMUTH_DIFFERENCE` | 160° | **[decided]** |
| `COARSE_RADIUS` | 1000 nm | **[decided]** |
| `FINE_FLOOR_RADIUS` | 10 nm | **[decided]** |
| `CONVERGENCE_TOLERANCE` | 0.01 nm (one tenth of the 0.1 nm target) | **[open]** |
| `MAX_ITERATIONS` | 10 (loop guard only) | **[open]** |
| `SHAPE_RATIO_THRESHOLD` | user proposal 1.5; recommendation 2.0 (see step 3) | **[open]** |
| `MIN_POINTS_FOR_SHAPE` | 15 points (≈ 6 sights) | **[open]** |
| `LEGENDARY_MIN_SIGHTS` | 6 | **[open]** |
| `MAX_SIGHTS` | 16 (→ 120 pairs, 240 candidate points) | **[open]** |

*Why `COARSE_RADIUS` is absurdly large:* step 1 is not meant to produce the
final estimate. It is meant to keep even quite bad sights in play so the
navigator can be warned in an informed way, while still separating the
true cluster from mirror points and gross blunders. Its margin is not
eroded by the step-1 simplifications: the geocentric starting position
skips parallax (Moon up to ~60 nm) and the geodetic/geometric conversion
(up to ~11.5 nm), both far below 1000 nm.

## Step 0 — Pair formation and geometry filter

**[decided]** For every pair `(i, j)`, `i < j`, of in-scope sights, compute
the intersection of the two circles of equal altitude by vector method
(no spherical trigonometry), using each sight's body direction `a`, `b`
(unit vectors) and zenith distances `za`, `zb`:

```
c     = a · b
alpha = (cos(za) − c·cos(zb)) / (1 − c²)
beta  = (cos(zb) − c·cos(za)) / (1 − c²)
gammaSquared = (1 − (alpha² + beta² + 2·alpha·beta·c)) / (1 − c²)
candidate± = alpha·a + beta·b ± sqrt(gammaSquared) · (a × b)
```

(`alpha·a + beta·b` lies in the plane of `a` and `b`, so it is orthogonal to
`a × b`; the two candidates are mirror images through that plane.)

**[decided]** Geometry filter, applied per pair, as early as possible:
- Central angle between the two bodies (`atan2(|a × b|, a · b)`) less than
  `MIN_BODY_SEPARATION` → pair rejected. This rejects Castor/Pollux,
  Betelgeuse/Bellatrix, the Moon now vs the Moon ten minutes ago, and the
  same body twice.
- Azimuth difference between the two bodies outside
  [`MIN_AZIMUTH_DIFFERENCE`, `MAX_AZIMUTH_DIFFERENCE`] → pair rejected.
  This rejects shallow cuts, including bodies near the same or opposite
  meridian.
- The step-1 twin rule (1000 nm) is the backstop for anything that escapes
  these two.

*Why filter on geometry rather than a list of named body combinations:* the
rule follows from the failure itself (circles meeting at a shallow angle),
needs no knowledge of which bodies are involved, and removes bad pairs
before any further work is spent on them.

**[open]** Where the azimuth difference is evaluated. On the first pass the
observer is at the geocentric start, where azimuth is undefined. Proposal:
evaluate it at the candidate point itself, after the intersection. By the
mirror symmetry above, both twins give the same azimuth difference folded
into [0°, 180°], so the filter is a property of the pair, not of the twin
chosen. *Recommendation: confirm this matches the existing implementation.*

Other outcomes per pair:
- **NO_INTERSECTION** — `gammaSquared < 0`: the circles do not meet. For
  real sights this almost always means one of the two is a blunder. Logged
  per sight.
- **DEGENERATE** — `1 − c²` below a numerical floor: already excluded by
  `MIN_BODY_SEPARATION` in practice; kept as a numerical guard.

## Handedness (few sights)

**[decided]** With only a few sights, the twin ambiguity is resolved by the
navigator rather than by clustering: the navigator identifies which body
of a pair was on the **left** and which on the **right**, as seen from his
own position. Handedness selects one twin. There is no ghost-cluster
detection.

Selection rule, with `left` and `right` the two bodies' unit direction
vectors and `candidate` a candidate point (also a unit vector, i.e. the
local vertical there):

```
keep the candidate for which  candidate · (left × right) < 0
```

*Derivation:* in a local East-North-Up frame, an observer facing north with
a body to the north (`left`) and a body to the east (`right`) has
`left × right = north × east = −up`, so the triple product with the local
vertical is negative when `right` is to the right of `left`. This holds for
any azimuth difference between 0° and 180°, which the geometry filter
guarantees. In terms of the intersection formula with `a = left`,
`b = right`: the kept point is `candidate−`. **The sign is to be verified by
a test case before use** (see "Verification scenarios").

**[open]** *Recommendation:*
- 2 sights: handedness is required; the result is a single candidate point.
- When handedness is offered beyond 2 sights, and how it is entered for
  more than two bodies (for example a left-to-right ordering of all bodies),
  is to be decided. When given, the unselected twin of each pair is dropped
  before step 1.
- With fewer than 2 sights: **NO_FIX**.

## Step 1 — Coarse clustering (gross separation)

**[decided]** Twin rule: if the twins of a pair lie within `COARSE_RADIUS`
of each other, the pair and both its candidate points are removed.
*Why:* twins lie close together exactly when the two circles are nearly
tangent — the badly conditioned cut. It is the backstop to the step-0
geometry filter, catching whatever that filter lets through.

**[decided]** Scoring: each remaining candidate point scores the number of
other remaining candidate points within `COARSE_RADIUS` of it. (Its own
twin can never count: twins closer than the radius were removed above.)

**[decided]** Tie-break: the first point in evaluation order that reaches
the best score wins. Revisit only if numerical instability is observed in
practice; more elaborate tie-breaking is not justified until then.

**[decided]** The top-scoring point and all candidate points within
`COARSE_RADIUS` of it are the **step-1 inliers** — the **pool**. The first
position estimate is their vector sum, normalized to a unit vector.

### Sight verdicts

**[decided]** A sight not party to any pool point is reported to the
navigator and removed from all further processing. Whether the cause is an
inconsistent sight or only badly placed bodies, both are **operator
mistakes**: choosing bodies in good general position is a navigator's skill
just as reading the sextant is. One verdict, reported as such:

| Verdict | Condition |
|---|---|
| `CONTRIBUTING` | party to ≥ 1 pool point |
| `REJECTED` | not party to any pool point |

**[open]** The on-screen report is a short line per rejected sight (body
name and time is likely all that fits on the Cardputer screen). The cause
(no pool point, all pairs removed by the geometry filter, number of
NO_INTERSECTION pairs) goes to the log only. *Recommendation: adopt.*

## Step 2 — Refinement iteration (tightest grouping)

**[decided]** Gear change: step 1 separates; step 2 hunts for the tightest
grouping.

Per iteration `k = 1, 2, …`, starting from the step-1 estimate:

1. **[decided]** Set the observer location to the previous estimate and
   re-run the location-dependent almanac and observation steps for the
   contributing sights (only those; re-entry point per the state-machine
   convention already in use: reset to the first position-dependent state).
2. **[decided]** Recompute the candidate points of every pair that
   contributed a point to the pool; from each pair's new twins, keep the
   one nearer the current estimate (or the one selected by handedness).
   Pool **membership** stays fixed from step 1; only the point positions
   are refreshed. All pool points take part in every iteration, and all
   pool points are plotted on the display, not only the CEP-inliers.
3. **[decided]** For each pool point, compute (chord) distances to all other
   pool points, sort nearest to furthest, and take the median as that
   point's **median neighbour distance** (its CEP50): with `m` other
   points, nearest-rank, the `ceil(m/2)`-th nearest (1-based). Smaller is
   better; the smallest wins.
   **[decided]** Tie-break: smaller CEP75 (the `ceil(0.75·m)`-th nearest,
   read from the same sorted list, no extra computation); if still tied, the
   first in evaluation order.
4. **[decided]** The winner's CEP-inliers are all pool points within its
   CEP50, plus all pool points within `FINE_FLOOR_RADIUS`. Equivalently,
   and to be implemented as such (one pass, no double counting):
   `selectionRadius = max(winnerMedianNeighbourDistance, FINE_FLOOR_RADIUS)`.
   *Why the 10 nm floor:* it rewards the skilled navigator — a tight circle
   needs both careful choice of geometry and great care in the sights — and
   a small but well-conditioned set is not cut in half on principle.
5. **[decided]** New estimate = normalized vector sum of the CEP-inliers.
6. Movement `movement_k` = great-circle angle between this and the
   previous estimate.

*Why the winner switching does not make the estimate jump:* the pool is
fixed and evaluated in the same order every time, and the estimate is the
**average of the CEP-inliers**, not the winning point itself. Two points
with similar high scores are expected to share nearly the same CEP-inliers,
so a change of winner barely moves the average. Two distinct pools of about
half the points each would not be degenerate geometry, but an error shared by
part of the sights: a sextant knocked, or the horizon changed, between the
halves of a round.

**[built]** *What it takes not to converge (tried 2026-12-25, a sweep in the
PC self test, not kept):* an estimate moves the intercepts only through what
depends on the observer's place: the Earth's flattening, the Moon's parallax,
the run. The self test's fixes shrink the movement 100 to 500 times each
iteration, so the 10-iteration guard is out of reach, short of a run of
several hundred nm above about 80° latitude. A growing movement needs a jump,
and the one found is a 2-cycle in the selection: two pool points almost
equally far from the winner, one or the other the median, each estimate
moving the intercepts just enough to swap them. The jump is their gap over the
number averaged, so it reaches `SETTLED_MOVEMENT` only when the spread is tens
of nm. Triggered by the same six bodies sighted from two places 60 nm apart,
each half with 0.1′ to 0.5′ of noise, the second half's noise scaled through
151 steps: 4 of them did not converge, a band of about 3% of the sweep, the
estimate alternating between two points 2.34 nm apart, CEP50 42 nm. At 5, 20
and 120 nm apart, none did. Not converging thus shows only on sets that step
3's spread condemns anyway; a tight set's flip is a fraction of a nm and
settles.

### Termination

**[decided]** If the estimate moved significantly, iterate again; if it
moved more than in the previous iteration, the solution is taken as not
converging and iteration stops.

**[open]** Exact rules, evaluated in this order:
- `movement_k ≤ CONVERGENCE_TOLERANCE` → **CONVERGED**.
- `k ≥ 2` and `movement_k > movement_(k−1)` → **DIVERGED**. (For `k = 1`
  there is no previous movement; the divergence test is skipped.)
- `k = MAX_ITERATIONS` → **DIVERGED** as well. This is a plain loop guard,
  not a separate outcome: given the argument above it should never trigger,
  and if it ever does, the geometry is degenerate and "not converging" is
  the right message.

*Recommendation: adopt; decide what is shown as position for DIVERGED
(proposal: the last estimate, clearly flagged).*

## Step 3 — Final fix and quality figures

**[decided]** The final position is the estimate of the last iteration
(reused, not recomputed).

**[decided]** **All pool points** are ranked by (chord) distance to the
final position — not only the last CEP-inliers. Nearest-rank quantiles over
the `n` pool points: CEP50 is the `ceil(0.5·n)`-th nearest, CEP75 the
`ceil(0.75·n)`-th nearest. Both are converted to great-circle distance in nm
for display. CEP50 is the fix's accuracy measure; the ratio CEP75/CEP50 is
evaluated as a shape check.

*Why all pool points:* the CEP-inliers were selected by a radius around the
winner, so their distances are cut off at that radius; their 75th
percentile cannot exceed it, which would push the ratio toward 1 and make
the shape check meaningless.

### What CEP50 means here

**[open]** CEP50 is the scatter of individual two-body fixes around the
averaged position — not the uncertainty of the averaged position itself,
which is smaller. As the displayed accuracy figure it is therefore
**conservative**, consistent with the worst-case approach of
`error-budget.md`. It must not later be "corrected" by dividing by √n: the
candidate points are correlated (every sight appears in several pairs), so
the effective sample size is well below the point count. *Recommendation:
record this rationale as decided.*

### The CEP75/CEP50 ratio

For candidate points scattered as a circular 2D normal distribution around
the true position, distances from the centre are Rayleigh-distributed:
`CEP_p = σ·√(−2·ln(1−p))`, so CEP50 ≈ 1.177σ, CEP75 ≈ 1.665σ, and

```
CEP75 / CEP50 = √(ln 4 / ln 2) = √2 ≈ 1.414
```

Real clusters are elongated (poorly cut pairs scatter along their weak
direction). In the limit of scatter along a single line the distances are
half-normal and the ratio is ≈ 1.705. A well-behaved normal cluster
therefore sits between **1.41 and 1.71**. Above that: a heavier tail than
normal — a remaining outlier or a partial second cluster. Below √2: a
lighter tail (a uniform disc gives 1.22); with many points suspicious, with
few points usually chance.

Sample size dominates. Simulated 5th / 50th / 95th percentile of the
measured ratio (independent normal points, centre = their mean):

| Points | ≈ Sights | Circular | Elongated 3:1 | Line |
|---|---|---|---|---|
| 6 | 4 | 1.10 / 1.50 / 2.70 | 1.13 / 1.69 / 3.50 | 1.16 / 1.90 / 5.29 |
| 10 | 5 | 1.13 / 1.46 / 2.22 | 1.18 / 1.64 / 2.76 | 1.22 / 1.81 / 3.55 |
| 15 | 6 | 1.15 / 1.41 / 1.94 | 1.20 / 1.58 / 2.36 | 1.24 / 1.69 / 2.81 |
| 28 | 8 | 1.19 / 1.40 / 1.75 | 1.26 / 1.55 / 2.07 | 1.31 / 1.68 / 2.40 |
| 45 | 10 | 1.22 / 1.39 / 1.65 | 1.31 / 1.55 / 1.93 | 1.36 / 1.67 / 2.18 |

The real candidate points are correlated, so their spread is wider than this
table shows. This table is a starting point only; the threshold is to be
calibrated by running synthetic sights (real star geometry, Gaussian
altitude noise of 1′–2′) through the actual pipeline — the same test bench
as the injected clock-offset test in `timekeeping.md`.

**[open]** Shape verdict:
- `n < MIN_POINTS_FOR_SHAPE` → **TOO_FEW_TO_JUDGE** (neither green nor red).
  This includes the 2-sight handedness fix (one point: no CEP; the point is
  shown, no rings).
- `CEP75 / CEP50 ≤ SHAPE_RATIO_THRESHOLD` → **CONSISTENT**.
- otherwise → **HEAVY_TAIL**.

*User proposal: threshold 1.5. Recommendation: 2.0 for 8+ sights, pending
calibration — at 1.5, a perfectly normal circular cluster is near the
threshold about half the time, and a normal elongated cluster (the usual
case) is usually over it.* `CEP50 = 0` (all points coincide, e.g. synthetic
data): verdict CONSISTENT, ratio not computed.

### Legendary fix

**[decided]** If both CEP50 and CEP75 lie within the 10 nm circle, the fix is
**LEGENDARY**. (Since CEP50 ≤ CEP75 always, the condition is
`CEP75 ≤ FINE_FLOOR_RADIUS`.)

**[open]** *Recommendation:* additionally require at least
`LEGENDARY_MIN_SIGHTS` contributing sights (three sights can land tight by
luck, and the premise is to reward many sights), and decide whether
LEGENDARY overrides HEAVY_TAIL (proposal: it does not).

## Display

Screen: Cardputer, 240 × 135 px — very small; every element must earn its
pixels. `H` = height of the plot area.

**[decided]** The final position is the centre of the screen. Scale is set
by one reference circle drawn at radius `0.25·H`:

- **CEP50 > 10 nm:** CEP50 is the reference circle and sets the scale. The
  10 nm circle is drawn inside it, **bold** — the primary visual cue to the
  tightness of the fix (big bold circle: good fix; small bold circle: bad
  fix). CEP75 is drawn as a circle.
- **CEP50 ≤ 10 nm:** the bold 10 nm circle is the reference and sets the
  scale. CEP50 and CEP75 are drawn as circles.

In both cases all pool points are plotted. At CEP50 = 10 nm both rules draw
the same picture, so the view never jumps.

**[decided]** Ring colour: green for CONSISTENT, red for HEAVY_TAIL;
everything golden for LEGENDARY.

**[open]** *Recommendations:*
- North-up, with a north marker.
- A neutral colour for TOO_FEW_TO_JUDGE.
- Every state also gets a non-colour cue — a short text label
  (`OK` / `CHECK` / `LEGENDARY` / `TOO FEW`) — because red/green is the most
  common colour-vision deficiency, and a night palette (below) cannot carry
  meaning in colour.
- **Night palette** (dim, red-only), since the fix is read in the dark after
  twilight sights and bright green/gold harms night vision. Selection
  mechanism to be decided.
- **Off-screen points:** at the reference radius of 34 px, CEP75 at 2×
  CEP50 is already off the top and bottom, and pool points can be hundreds
  of nm out. Draw a tick at the screen edge in the direction of each
  clipped point, plus a count of clipped points.
- **Minimum drawn size** for the bold 10 nm circle when it shrinks below a
  few pixels (CEP50 of a few hundred nm), so "tiny" remains visible.
- CEP-inliers of the last iteration drawn filled; other pool points hollow.

**[open]** Text that must accompany the plot (hand-verifiability), possibly
on a second page given the screen size: latitude/longitude, CEP50 and CEP75
in nm, the ratio, number of contributing sights and pool points,
termination outcome, and the rejected sights.

**[built]** 2026-12-16: the non-fix outcomes have screens of their own. NO_FIX says why: no sights, one sight,
or, of two or more, how many pairs were under 20° apart, had circles that only touch, or cut under 20°, and that
bodies wide apart in azimuth cut well (the counts are in `fix_result_t`, not in the result log). DIVERGED shows
"NOT converging", the last two movements of the estimate, the sights used, and "Last estimate, NOT a fix" above the
position, then a page saying the sights disagree, and to look at Observations > Plot and retake or exclude the odd
ones; then the run, as before.
**[built]** 2026-12-16, decided by the user: the last estimate is kept as FIX only if the navigator says so. A 1/0
question follows the page ("Keep the estimate as FIX anyway? It is NOT a fix", 1 No, 0 Keep): when it is the only
position there is, the navigator may want it anyway. Kept, it is marked calculated and gets a dated waypoint, as a
fix does; not kept, FIX stays as it was. The estimate is in the result log and on the Plot either way.

## Logging

**[open]** In line with the existing decision that values are saved for a
separate validation mechanism rather than flagged inside the calculation,
log per run: every pair with its outcome (rejected by the geometry filter
and which test, NO_INTERSECTION, removed by the twin rule, kept), handedness
inputs, every candidate point with its step-1 score, pool membership,
per-iteration median neighbour distance, CEP75 and CEP-inlier membership,
the movement per iteration, the termination outcome, the final
CEP50/CEP75/ratio, and every sight verdict with its cause. Enough to redo
the whole selection by hand.

## Implementation notes

- **[decided]** (project-wide) Doubles for all of this math; no heap
  allocation in runtime code.
- **[open]** Fixed-size arrays bounded by `MAX_SIGHTS`. Candidate points as
  three doubles each (240 × 24 B ≈ 5.8 kB). Do **not** build a full
  point-to-point distance matrix (240² doubles ≈ 460 kB): compute one
  point's distances into a single reusable buffer, sort it (or select the
  two needed ranks), read off CEP50 and CEP75, then move to the next point.
- Compute cost is not a concern (see `CLAUDE.md`); no optimization beyond
  the memory point above without profiling data.

## Assumptions and known limits

- **Running fix** **[built]**. With a course and a speed set, the fix is
  for the time of the latest sight, and each sight is moved on to it:
  step 8 of the reduction rotates the body's ground position by the
  rotation that carries the observer's location at the sight onto the one
  at the fix, and keeps the zenith angle. That is exact: the circle of
  position moves rigidly with the observer. The location at the sight is
  found back from the current estimate along the rhumb line of the run, and
  the sight is reduced there (parallax, vertical); the iteration refines
  both together. One course and one speed for the whole series: a series
  is taken on a steady platform. The run from the earliest sight to the
  latest is limited to `FIX_MAX_RUN`, 20 nm: the course and speed are
  known to a few percent, so beyond that the run is less certain than a
  sight. Without a course or a speed, or at speed 0, the fix is stationary,
  as before. Set and drift, and magnetic courses, belong with the
  loxodromic calculations and are not applied here.
- **Clock error and Moon pairs.** A clock error displaces star–Moon pairs
  in both latitude and longitude, in a pair-specific direction (see
  `timekeeping.md`). With position as the only unknown, step 1 or 2 may
  reject such pairs as outliers or blur the cluster. Whether δt joins the
  scoring, or the gross clock check runs first as a gate, is **[open]**.
- **Systematic errors** (sextant index error, consistent personal error)
  shift every sight alike and converge confidently to a biased position;
  undetectable from the sights alone (as already noted in
  `sight-reduction.md`).
- **Breakdown.** No robust method can separate "noisy but consistent" from
  "tight core plus blunder" once outliers approach half the pool and the
  inliers are widely spread. HEAVY_TAIL, TOO_FEW_TO_JUDGE and DIVERGED
  exist so the device says so instead of reporting false confidence.

## Verification scenarios (for implementation tests)

**[open]** Synthetic sight sets with known truth:
1. Noise-free sights, 8 bodies well spread → CONVERGED, CEP ≈ 0, LEGENDARY.
2. 1′ Gaussian noise, 8 bodies → CONSISTENT, CEP50 ≈ 1–2 nm.
3. As 2, plus one 30′ blunder (wrong limb) → blunder sight REJECTED, fix
   unaffected.
4. Two sights with handedness given → the true point is selected; swapping
   left and right selects the mirror point (verifies the sign of the
   handedness rule). **[built 2026-12-25]** as `test_two_sight_fix`, and on
   the device as Observations > Two-sight fix (`calculate_two_sight_fix`).
5. Castor + Pollux, plus distant bodies → Castor/Pollux pair rejected by
   `MIN_BODY_SEPARATION`; two bodies near the same meridian rejected by the
   azimuth test.
6. Storm case: 10′ Gaussian noise, 8 bodies → wide but honest CEP50, no
   collapse to two agreeing pairs.
7. Ratio calibration: many runs of 2 at 6, 8 and 10 sights; record the
   CEP75/CEP50 distribution to set `SHAPE_RATIO_THRESHOLD`.

## Impact on other docs (to be applied once this draft is settled)

- `sight-reduction.md`: the linearized least-squares batch solve and the
  "two-sight direct intersection" become parts of this mechanism; open items
  "weighting sights by quality" and "DOP-like conditioning metric" are
  answered here (geometry filter, twin rule, median-based scoring, CEP
  ratio). The "geocentric only, topocentric would be circular" note is
  superseded by iterating the almanac at the estimate.
- `error-budget.md`: the open item "data-derived confidence figure per fix"
  is answered by CEP50/CEP75.
- `timekeeping.md`: cross-reference the clock-error / Moon-pair interaction
  above; estimator B's position part is this mechanism.
- `CLAUDE.md`: add this file to the docs list.
