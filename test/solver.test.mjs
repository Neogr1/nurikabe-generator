import assert from 'node:assert/strict'
import { spawnSync } from 'node:child_process'
import test from 'node:test'
import { withNativeGenerator } from '../scripts/native.mjs'

const size = 3
const area = size * size

function neighbors(index) {
  const row = Math.floor(index / size)
  const col = index % size
  return [
    ...(row > 0 ? [index - size] : []),
    ...(row + 1 < size ? [index + size] : []),
    ...(col > 0 ? [index - 1] : []),
    ...(col + 1 < size ? [index + 1] : []),
  ]
}

function components(bits, color) {
  const remaining = new Set(bits.flatMap((bit, index) => bit === color ? [index] : []))
  const regions = []
  for (const first of remaining) {
    const region = [first]
    remaining.delete(first)
    for (const cell of region) {
      for (const next of neighbors(cell)) {
        if (remaining.delete(next)) region.push(next)
      }
    }
    regions.push(region)
  }
  return regions
}

function enumerateColorings() {
  const colorings = []
  for (let mask = 1; mask < (1 << area); mask++) {
    const bits = Array.from({ length: area }, (_, index) => (mask >> index) & 1)
    if (components(bits, 0).length > 1) continue
    const pondStarts = [0, 1, 3, 4]
    if (pondStarts.some(i => [i, i + 1, i + size, i + size + 1].every(cell => !bits[cell]))) continue
    colorings.push({ bits, islands: components(bits, 1) })
  }
  return colorings
}

const colorings = enumerateColorings()

function oracle(grid) {
  return colorings.filter(({ bits, islands }) =>
    grid.every((clue, i) => clue === 0 || bits[i] === 1)
    && islands.every(island => {
      const clues = island.map(cell => grid[cell]).filter(clue => clue !== 0)
      return clues.length === 1 && clues[0] === island.length
    }),
  ).map(({ bits }) => bits)
}

function gridWith(...clues) {
  const grid = Array(area).fill(0)
  for (const [index, clue] of clues) grid[index] = clue
  return grid
}

function allClueAssignments(islands, grid, cases, index = 0) {
  if (index === islands.length) {
    cases.set(JSON.stringify(grid), grid.slice())
    return
  }
  const island = islands[index]
  for (const cell of island) {
    grid[cell] = island.length
    allClueAssignments(islands, grid, cases, index + 1)
    grid[cell] = 0
  }
}

function verify(executable, grids, { n = size, milliseconds = 10000, maxNodes } = {}) {
  const args = ['--verify', n, milliseconds]
  if (maxNodes !== undefined) args.push(maxNodes)
  const result = spawnSync(executable, args.map(String), {
    input: grids.map(grid => grid.join(' ')).join('\n') + '\n',
    encoding: 'utf8', maxBuffer: 16 * 1024 * 1024,
    timeout: Math.max(30000, milliseconds * grids.length + 5000),
  })
  assert.ifError(result.error)
  assert.equal(result.status, 0, result.stderr)
  const proofs = result.stdout.trim().split('\n').map(line => JSON.parse(line))
  assert.equal(proofs.length, grids.length)
  return proofs
}

// Compile into a temporary directory once for this maintained native test suite.
await withNativeGenerator(async executable => {
  await test('native solver classifies 3×3 puzzles against an exhaustive coloring oracle', () => {
    const blank = gridWith()
    const cases = new Map([[JSON.stringify(blank), blank]])
    for (const { islands } of colorings) {
      allClueAssignments(islands, gridWith(), cases)
    }
    // Every one-clue and two-clue layout includes impossible clue combinations.
    for (let first = 0; first < area; first++) {
      for (let firstSize = 1; firstSize <= area; firstSize++) {
        const single = gridWith([first, firstSize])
        cases.set(JSON.stringify(single), single)
        for (let second = first + 1; second < area; second++) {
          for (let secondSize = 1; secondSize <= area; secondSize++) {
            const pair = gridWith([first, firstSize], [second, secondSize])
            cases.set(JSON.stringify(pair), pair)
          }
        }
      }
    }

    const grids = Array.from(cases.values())
    const actuals = verify(executable, grids)
    for (const [index, grid] of grids.entries()) {
      const key = JSON.stringify(grid)
      const expected = oracle(grid)
      const actual = actuals[index]
      assert.equal(actual.status, ['none', 'unique', 'multiple'][Math.min(2, expected.length)], key)
      if (expected.length) {
        assert.ok(expected.some(bits => JSON.stringify(bits) === JSON.stringify(actual.solution)), key)
      } else {
        assert.equal(actual.solution, null, key)
      }
      if (expected.length >= 2) {
        assert.notDeepEqual(actual.alternate, actual.solution, key)
        assert.ok(expected.some(bits => JSON.stringify(bits) === JSON.stringify(actual.alternate)), key)
      } else {
        assert.equal(actual.alternate, null, key)
      }
    }
  })

  await test('native solver returns timeout for expired time and exhausted search budgets', () => {
    const grid = gridWith([0, 2], [8, 2])
    for (const options of [{ milliseconds: 0 }, { maxNodes: 0 }]) {
      const [result] = verify(executable, [grid], options)
      assert.equal(result.status, 'timeout')
      assert.equal(result.solution, null)
      assert.equal(result.alternate, null)
    }
  })

  await test('native search cannot claim uniqueness when its budget expires after a first solution', () => {
    const grid = gridWith([0, 5])
    const solutions = oracle(grid)
    assert.ok(solutions.length >= 2)
    assert.equal(verify(executable, [grid])[0].status, 'multiple')
    let partial
    for (let maxNodes = 1; maxNodes <= 512; maxNodes++) {
      const [result] = verify(executable, [grid], { maxNodes })
      if (result.status === 'timeout' && result.solution !== null) {
        partial = result
        break
      }
      if (result.status === 'multiple') break
    }
    assert.ok(partial, 'Expected a search budget that expires after the first solution')
    assert.equal(partial.status, 'timeout')
    assert.equal(partial.alternate, null)
    assert.ok(solutions.some(bits => JSON.stringify(bits) === JSON.stringify(partial.solution)))
  })

  await test('native verification rejects malformed clue grids', () => {
    const malformed = [
      '0 0',
      gridWith([4, -1]).join(' '),
      gridWith([4, 1.5]).join(' '),
      gridWith([8, 1.5]).join(' '),
      gridWith([4, area + 1]).join(' '),
      'not-a-grid',
    ]
    for (const input of malformed) {
      const result = spawnSync(executable, ['--verify', '3', '10000'], {
        input: input + '\n', encoding: 'utf8', timeout: 30000,
      })
      assert.ifError(result.error)
      assert.equal(result.status, 2, input)
      assert.equal(result.stdout, '', input)
      assert.ok(result.stderr.trim(), input)
    }
  })

  await test('native clues preserve values above the range of an 8-bit integer', () => {
    const grid = Array(900).fill(0)
    grid[899] = 900
    const [result] = verify(executable, [grid], { n: 30 })
    assert.equal(result.status, 'unique')
    assert.equal(result.solution.length, 900)
    assert.ok(result.solution.every(bit => bit === 1))
    assert.equal(result.alternate, null)
  })

})
