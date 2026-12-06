# Algorithm notes

The generator has two stages: find a valid complete coloring, then choose one clue location in each island so that the coloring is unique.

## Layout search

The board starts as sea. A step toggles one cell and scores the resulting connected land components against a size-dependent target for clue count, total land, and island-size histogram. The score also penalizes components above nine cells and empty 2×2 sea squares. If a sea component would become disconnected, the move is rejected. Candidate layouts are retained only when the sea is connected and every 2×2 square contains land.

The score search uses a cooling acceptance probability for worse moves. Empty 2×2 squares receive extra sampling weight so the search can repair them early. The target histogram is sampled around the profile for the selected style; it is not a fixed repeating template.

Layouts are also checked against style-specific clue-count and land-area ranges. On boards of size 15 and above, clue positions must pass a nearest-neighbor spacing check. Once a candidate is unique, boards 15–19 are limited to 43% of cells forced as sea before the first branch; boards 20 and larger use a 36% limit. This is an opening-difficulty filter, not part of the Nurikabe rules.

## Clues and counterexamples

Each island needs one clue, placed on one of its cells. Before general clue search, the generator checks whether removing one island cell and adding a same-size replacement elsewhere preserves the complete coloring rules. Such a move forces a clue at the removed cell. If an island has competing forced cells, the layout is edited before clue search continues.

For a tentative clue placement, the native solver searches for a legal coloring. A second coloring is converted into a set of clue-placement choices that would rule it out: for each intended island, a clue cannot sit on a cell that the alternative treats as a sea cell or as part of a differently sized island. The next placement must satisfy at least one choice from every recorded alternative. A bounded recursive search selects those placements, then the full solver checks the result again.

If the solver finds another alternative, the generator records it and continues. If it cannot place clues around the accumulated alternatives, a local exchange changes the coloring and the clue search restarts. A fresh layout is attempted after the bounded layout revisions fail.

For boards above 20×20, an 8×8 window can be searched while cells outside the window are fixed to the intended solution. This restricted search is only a fast way to discover a counterexample. It cannot certify uniqueness. Acceptance always requires an unrestricted solve of the full board.

Each fresh layout attempt draws a new style in `mixed` mode. The generator permits up to 400 layout attempts and up to six clue-guided revisions of one layout. Clue placement gets 28 trials below size 15, 46 trials for sizes 15–20, and 104 trials above size 20. The overall deadline applies to layout search, revisions, and uniqueness checks.

## Exact solver

The solver assigns sea or land to every cell and propagates forced cells before branching. It checks island size and reachability, sea connectivity, clue ownership, and the no-2×2-sea rule. Search stops after two solutions because that is enough to distinguish unique from multiple. A deadline or node budget produces `timeout`, including when one solution has already been found.

## Concept profiles

The ten additional concept styles use their own island-size histograms and land/clue density targets. Forbidden clue sizes receive an extra layout penalty; a hard histogram check rejects a layout unless it meets the profile percentages documented in the README. Layout edits preserve these same checks. `edge-clues` also rewards islands touching the perimeter and initially places their clues on perimeter cells. Its 35% threshold is checked again after counterexample-guided clue placement. Concept styles use their own distributions instead of the standard spacing filter. The standard initial-sea difficulty cap is also omitted for these concept profiles. None of these profile checks replaces the unrestricted uniqueness proof. All profiles keep the existing caller-supplied budget and the 10-second default at 20×20; an exhausted search returns no board.

At 20×20, `no-small-clues`, `open-center`, and `extremes` first try certified irregular starter grids stored in the source. The random walk moves clues to cells that were sea in the preceding solution; every accepted move needs an unrestricted unique proof and may reshape the solution globally. The no-small-clues walk can also change clue sizes within 3–9. A result needs six accepted geometry-changing moves, at most 18% of clues in any row or column, and at least 50% bent islands for no-small-clues. The starter itself is never returned. The walk gets at most eight seconds of the caller's original budget, then falls back to stochastic layout search. Spatial profiles use a center/corner width of `max(1, floor(size / 5))`, giving exactly 4×4 at 20×20.
