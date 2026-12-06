import assert from 'node:assert/strict'
import { spawnSync } from 'node:child_process'
import test from 'node:test'
import { withNativeGenerator } from '../scripts/native.mjs'

function components(bits, size, color) {
  const unseen = new Set(bits.flatMap((bit, index) => bit === color ? [index] : []))
  const result = []
  for (const start of unseen) {
    unseen.delete(start)
    const cells = [start]
    for (let head = 0; head < cells.length; head++) {
      const cell = cells[head]
      const neighbors = [
        ...(cell >= size ? [cell - size] : []),
        ...(cell + size < bits.length ? [cell + size] : []),
        ...(cell % size > 0 ? [cell - 1] : []),
        ...(cell % size + 1 < size ? [cell + 1] : []),
      ]
      for (const next of neighbors) {
        if (unseen.delete(next)) cells.push(next)
      }
    }
    result.push(cells)
  }
  return result
}

function validateSolution(size, clues, solution) {
  if (!Array.isArray(solution) || solution.length !== size * size
    || solution.some(bit => bit !== 0 && bit !== 1)) return 'invalid solution grid'
  if (clues.some((clue, index) => clue > 0 && solution[index] !== 1)) return 'a clue is in the sea'
  for (let row = 0; row < size - 1; row++) {
    for (let col = 0; col < size - 1; col++) {
      const cell = row * size + col
      if ([cell, cell + 1, cell + size, cell + size + 1].every(index => solution[index] === 0)) {
        return '2×2 sea square'
      }
    }
  }
  const seas = components(solution, size, 0)
  if (seas.length !== 1) return 'sea is disconnected'
  for (const island of components(solution, size, 1)) {
    const islandClues = island.map(cell => clues[cell]).filter(Boolean)
    if (islandClues.length !== 1 || islandClues[0] !== island.length) return 'island does not match its clue'
  }
  return null
}

function generate(executable, size, seed, style, limit = 10_000) {
  const result = spawnSync(executable, ['--once', size, limit, seed, style].map(String), {
    encoding: 'utf8',
    timeout: limit + 5_000,
    maxBuffer: 1024 * 1024,
  })
  assert.ifError(result.error)
  assert.equal(result.status, 0, `${style} seed ${seed}: ${result.stderr}`)
  return JSON.parse(result.stdout)
}

function verify(executable, size, grid, limit = 10_000) {
  const result = spawnSync(executable, ['--verify', size, limit].map(String), {
    input: `${grid.join(' ')}\n`,
    encoding: 'utf8',
    timeout: limit + 5_000,
  })
  assert.ifError(result.error)
  assert.equal(result.status, 0, result.stderr)
  return JSON.parse(result.stdout)
}

await withNativeGenerator(async executable => {
  await test('small-clue styles satisfy their limits and produce a uniquely solvable grid', () => {
    for (const [style, seed] of [['few-ones', 180212], ['no-ones', 180213]]) {
      const size = 7
      const grid = generate(executable, size, seed, style)
      const clues = grid.filter(Boolean)
      const ones = clues.filter(clue => clue === 1).length
      if (style === 'no-ones') assert.equal(ones, 0)
      else assert.ok(ones * 10 <= clues.length)

      const proof = verify(executable, size, grid)
      assert.equal(proof.status, 'unique')
      assert.equal(validateSolution(size, grid, proof.solution), null)
    }
  })

  await test('concept profiles enforce their clue metrics and retain a full uniqueness proof', () => {
    const profiles = {
      'no-small-clues': (c, n) => !c.some(x => x <= 2),
      'no-two-three': (c, n) => !c.some(x => x === 2 || x === 3),
      'many-large': (c, n) => c.filter(x => x >= 5 && x <= 9).length >= c.length * .40,
      'many-threes': (c, n) => c.filter(x => x === 3).length >= c.length * .55,
      'many-small': (c, n) => c.filter(x => x <= 2).length >= c.length * .55 && n <= c.length * .25,
      'wide-sea': (c, n) => c.reduce((a, x) => a + x, 0) <= 49 * .36 && n <= c.length * .25,
      'extremes': (c, n) => n >= c.length * .10 && c.filter(x => x >= 7).length >= c.length * .15
        && c.filter(x => x >= 3 && x <= 6).length <= c.length * .35,
      'edge-clues': (c, n, grid) => grid.filter((x, i) => x &&
        (i < 7 || i >= 42 || i % 7 === 0 || i % 7 === 6)).length >= c.length * .35,
    }
    for (const [style, accepts] of Object.entries(profiles)) {
      const grid = generate(executable, 7, 12345, style)
      const clues = grid.filter(Boolean)
      assert.ok(accepts(clues, clues.filter(x => x === 1).length, grid), style)
      const proof = verify(executable, 7, grid)
      assert.equal(proof.status, 'unique', style)
      assert.equal(validateSolution(7, grid, proof.solution), null, style)
    }
  })

  await test('20×20 concept profiles complete within the default ten-second budget', t => {
    for (const [style, seed] of [
      ['no-small-clues', 20262901], ['many-large', 20263105],
      ['open-center', 20262903], ['corner-clues', 20262803], ['extremes', 20263011],
    ]) {
      const started = Date.now()
      const grid = generate(executable, 20, seed, style)
      t.diagnostic(`${style}: ${Date.now() - started} ms generation (10,000 ms budget)`)
      const proof = verify(executable, 20, grid)
      assert.equal(proof.status, 'unique', style)
      assert.equal(validateSolution(20, grid, proof.solution), null, style)
      const clues = grid.filter(Boolean)
      if (style === 'no-small-clues') {
        assert.ok(clues.every(x => x >= 3))
        const islands = components(proof.solution, 20, 1)
        const bent = islands.filter(cells => !cells.every(i => Math.floor(i / 20) === Math.floor(cells[0] / 20))
          && !cells.every(i => i % 20 === cells[0] % 20)).length
        assert.ok(bent >= islands.length * .5)
      }
      if (style === 'extremes') {
        assert.ok(clues.filter(x => x === 1).length >= clues.length * .10)
        assert.ok(clues.filter(x => x >= 7 && x <= 9).length >= clues.length * .15)
        assert.ok(clues.filter(x => x >= 3 && x <= 6).length <= clues.length * .35)
      }
      if (style === 'many-large') assert.ok(clues.filter(x => x >= 5 && x <= 9).length >= clues.length * .4)
      if (style === 'open-center') assert.ok(grid.every((v, i) => !v || Math.floor(i / 20) < 8
        || Math.floor(i / 20) > 11 || i % 20 < 8 || i % 20 > 11))
      if (style === 'corner-clues') for (const [y, x] of [[0,0], [0,16], [16,0], [16,16]]) {
        assert.ok(grid.some((v, i) => v && Math.floor(i / 20) >= y && Math.floor(i / 20) < y + 4
          && i % 20 >= x && i % 20 < x + 4))
      }
    }
  })

  await test('the balanced 20×20 generator returns a board with a unique proof', () => {
    const size = 20
    const grid = generate(executable, size, 20261119, 'balanced')
    const proof = verify(executable, size, grid)
    assert.equal(proof.status, 'unique')
    assert.equal(validateSolution(size, grid, proof.solution), null)
  })
})
