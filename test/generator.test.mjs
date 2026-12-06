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
  assert.equal(result.status, 0, result.stderr)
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

  await test('the balanced 20×20 generator returns a board with a unique proof', () => {
    const size = 20
    const grid = generate(executable, size, 20261119, 'balanced')
    const proof = verify(executable, size, grid)
    assert.equal(proof.status, 'unique')
    assert.equal(validateSolution(size, grid, proof.solution), null)
  })
})
