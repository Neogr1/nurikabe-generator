# Nurikabe Generator

A C++17 program that generates Nurikabe clue grids and checks whether each grid has exactly one solution. The generator is intended for offline or server-side use and has no dependency on a website or puzzle UI.

[한국어 안내](README.ko.md)

## Requirements

- A GCC or Clang C++17 compiler (`c++` by default; set `CXX` to use another compiler)
- Node.js 18 or later for the command wrappers and tests
- No npm packages to install

## Build and use

```sh
npm test
npm run build
npm run generate -- --size 20 --count 1 --seed 20261119 --style mixed --output puzzle.json
npm run verify -- --input puzzle.json
```

Generation supports boards from 5×5 through 30×30. Its default per-puzzle search limit is 10 seconds for boards up to 20×20 and 120 seconds above 20×20. Set `--time-limit-ms` to override it. A puzzle is written only after the native search proves it unique; if the limit expires, generation fails and does not write a partial pack.

For a quick run without keeping a file, use `--output -` to print the pack as JSON on standard output. Progress and the seed are written to standard error.

The JSON format stores each clue grid as a flat array in row-major order. Zero means an empty cell; positive values are island clues. The seed and selected style are included so a generation run can be recorded and repeated.

## Styles

| Style | Description |
| --- | --- |
| `mixed` | Chooses a balanced, few-ones, or no-ones profile for each layout attempt. |
| `balanced` | Uses the clue-count and island-size ranges tuned against the registered puzzle sets. |
| `few-ones` | Limits 1 clues to at most 10% of clues. |
| `no-ones` | Generates grids without 1 clues. |
| `no-small-clues` | No 1 or 2 clues. |
| `no-two-three` | No 2 or 3 clues. |
| `many-large` | At least 40% of clues are 5–9. |
| `many-threes` | At least 55% of clues are 3. |
| `many-small` | At least 55% are 1–2; at most 25% are 1. |
| `wide-sea` | Clue sum is at most 36% of board area; at most 25% are 1. |
| `extremes` | At least 10% are 1, at least 15% are 7–9, and at most 35% are 3–6. |
| `edge-clues` | At least 35% of clue cells are on the outermost row or column. |
| `open-center` | No clue in the central 4×4 area at 20×20. |
| `corner-clues` | At least one clue in each 4×4 corner at 20×20. |

The mixed profile selects `balanced`, `few-ones`, and `no-ones` with probabilities 60%, 30%, and 10%. These are attempt weights, not promises about the final number of puzzles in a pack.

## Native commands

`npm run build` writes the executable to `build/nurikabe`. It can also be compiled directly:

```sh
c++ -std=c++17 -O3 -DNDEBUG src/main.cpp src/solver.cpp src/generator.cpp -o build/nurikabe
build/nurikabe 20 1 10000 20261119 balanced
```

The native command takes `SIZE COUNT TIME_LIMIT_MS SEED [STYLE]` and prints one flat clue grid per line. Add `--once` before those arguments to generate a single puzzle. The verifier reads one flat clue grid per line:

```sh
printf '%s\n' '0 0 3 0 0 0 0 0 0' | build/nurikabe --verify 3 10000
```

Verification reports `none`, `unique`, `multiple`, or `timeout`. Only `unique` means the search completed and found no second solution. A timeout never counts as a uniqueness proof. The JSON wrapper in `scripts/verify.mjs` accepts the pack produced by the generator and includes a witness grid for each result.

## How generation works

The generator first searches for a complete coloring. It begins with an all-sea board and flips cells while scoring the number of land cells, island count, island-size distribution, and forbidden 2×2 sea squares. Moves that improve the score are accepted; early in the search, some worse moves are accepted too. This lets layouts move between shapes instead of getting stuck at the first locally good arrangement. A layout is kept only when every island is at most nine cells, the sea is connected, and the 2×2 rule holds.

Clue positions are then selected inside those islands. If the exact solver finds a second valid coloring, the generator records where that alternative disagrees with the intended islands. Later clue placements must rule out every recorded alternative. When the current layout cannot do that, the generator makes a small land/sea exchange and tries again. It can also change a layout when a single island admits more than one same-size shape.

The exact solver checks island sizes and boundaries, the connected sea, and every 2×2 square while it searches. For boards above 20×20, small regions with the rest of the intended coloring fixed are used only to find useful counterexamples quickly. They are never used to certify uniqueness: every returned puzzle still receives a full-board search without those fixed cells.

The restrictive 20×20 no-small-clues, open-center, and extremes profiles can start from certified irregular grids and require six proof-checked clue moves before returning a new puzzle. Other concept styles use their histogram/spatial layout checks.

The random number generator is seeded with the value shown in the output. A fixed seed gives a repeatable search order; a tight deadline can still make results depend on machine speed.

For the original balanced and small-clue styles on boards 15×15 and larger, the generator also rejects clue layouts with very regular spacing. After finding a unique solution, it checks how many sea cells can already be forced by propagation before branching; larger boards have a limit on that count to avoid overly obvious openings. See [Algorithm notes](docs/algorithm.md) for the search limits and solver behavior.

## Tests and benchmark

`npm test` compares the native solver with an exhaustive coloring oracle on 3×3 boards, checks timeout and malformed-input behavior, checks generated clue styles, and generates a 20×20 board followed by a uniqueness proof.

Run additional timing trials with:

```sh
npm run benchmark -- --sizes 20,25,30 --trials 3 --seed 13626027
```

The benchmark reports generation wall time, clue-size percentages, land coverage, and clue spacing. Compilation and the follow-up solver check are not included in generation timings.

## Project layout

| Path | Purpose |
| --- | --- |
| `src/generator.cpp` | Random layout search and counterexample-guided clue placement |
| `src/solver.cpp` | Exact Nurikabe search and uniqueness classification |
| `src/main.cpp` | Native generation and verification CLI |
| `scripts/generate.mjs` | Builds the native tool and writes a JSON puzzle pack |
| `scripts/verify.mjs` | Verifies a puzzle pack and returns solution witnesses |
| `scripts/benchmark.mjs` | Measures generation time and puzzle statistics |
| `test/` | Solver oracle and generator regression tests |
