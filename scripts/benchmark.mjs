import { spawnSync } from 'node:child_process'
import { parseArgs } from 'node:util'
import { defaultGenerationTimeLimit, generationStyles, withNativeGenerator } from './native.mjs'

const { values } = parseArgs({
  options: {
    sizes: { type: 'string', default: '5,7,10,15,20' },
    trials: { type: 'string', default: '5' },
    seed: { type: 'string', default: '20261119' },
    'time-limit-ms': { type: 'string' },
    style: { type: 'string', default: 'mixed' },
    help: { type: 'boolean', short: 'h' },
  },
})

if (values.help) {
  console.log(`Usage: node frontend/scripts/nurikabe_test.js [--sizes 5,7,10,15,20,25,30] [--trials 5] [--seed 20261119] [--time-limit-ms <ms>] [--style ${generationStyles.join('|')}]`)
  process.exit(0)
}

const sizes = values.sizes.split(',').map(Number)
const trials = Number(values.trials)
const seed = Number(values.seed)
const timeLimitOverride = values['time-limit-ms'] === undefined ? undefined : Number(values['time-limit-ms'])
if (!generationStyles.includes(values.style)) throw new RangeError(`Choose --style from ${generationStyles.join(', ')}`)

if (sizes.some(n => !Number.isInteger(n) || n < 5 || n > 30)
    || new Set(sizes).size !== sizes.length || !Number.isSafeInteger(trials) || trials < 1
    || !Number.isInteger(seed) || seed < 0 || seed > 0xffffffff
    || (timeLimitOverride !== undefined && (!Number.isFinite(timeLimitOverride) || timeLimitOverride <= 0))) {
  throw new RangeError('Choose unique sizes from 5 to 30, positive trial count and time limit, and a 32-bit unsigned seed')
}

function signature(grid) {
  return grid.map(clue => clue || '').join(',')
}

function average(numbers) {
  return numbers.reduce((sum, value) => sum + value, 0) / numbers.length
}

function cluesOf(grid) {
  return grid.flatMap((size, pos) => size ? [{ pos, size }] : [])
}

function describeBoards(n, boards) {
  const rows = boards.map(grid => {
    const clues = cluesOf(grid)
    const sizes = clues.map(clue => clue.size)
    const nearest = clues.map(({ pos }) => Math.min(...clues.filter(other => other.pos !== pos)
      .map(other => Math.abs(Math.floor(pos / n) - Math.floor(other.pos / n)) + Math.abs(pos % n - other.pos % n))))
    return {
      clues: clues.length,
      singletonPercent: 100 * sizes.filter(size => size === 1).length / clues.length,
      twoPercent: 100 * sizes.filter(size => size === 2).length / clues.length,
      threePercent: 100 * sizes.filter(size => size === 3).length / clues.length,
      fourPercent: 100 * sizes.filter(size => size === 4).length / clues.length,
      fiveOrMorePercent: 100 * sizes.filter(size => size >= 5).length / clues.length,
      landPercent: 100 * sizes.reduce((sum, size) => sum + size, 0) / (n * n),
      largestClue: Math.max(...sizes),
      nearestClue: average(nearest.filter(Number.isFinite)),
      nearCluePercent: 100 * nearest.filter(distance => distance <= 2).length / clues.length,
    }
  })
  return Object.fromEntries(Object.keys(rows[0]).map(key => [key, average(rows.map(row => row[key])).toFixed(1)]))
}

function solutionError(n, grid, solution) {
  if (solution.length !== grid.length || solution.some(bit => bit !== 0 && bit !== 1)) return 'invalid solution bits'
  const visited = new Set()
  let seaRegions = 0
  for (let i = 0; i < solution.length; i++) {
    const color = solution[i]
    const row = Math.floor(i / n)
    const col = i % n
    if (!color && grid[i]) return 'a clue is in the sea'
    if (!color && row < n - 1 && col < n - 1 && !solution[i + 1] && !solution[i + n] && !solution[i + n + 1]) {
      return '2×2 sea square'
    }
    if (visited.has(i)) continue
    const region = [i]
    visited.add(i)
    for (const cell of region) {
      const neighbors = []
      if (cell >= n) neighbors.push(cell - n)
      if (cell + n < solution.length) neighbors.push(cell + n)
      if (cell % n > 0) neighbors.push(cell - 1)
      if (cell % n < n - 1) neighbors.push(cell + 1)
      for (const next of neighbors) {
        if (solution[next] === color && !visited.has(next)) {
          region.push(next)
          visited.add(next)
        }
      }
    }
    if (!color) {
      seaRegions++
      if (seaRegions > 1) return 'disconnected sea'
    } else {
      const clues = region.map(cell => grid[cell]).filter(Boolean)
      if (clues.length !== 1 || clues[0] !== region.length) return 'island does not match its clue'
    }
  }
  return null
}

async function runTrials(executable, n) {
  const timeLimitMs = timeLimitOverride ?? defaultGenerationTimeLimit(n)
  const generated = []
  const seen = new Set()
  const durations = []
  let failures = 0

  for (let i = 0; i < trials; i++) {
    const trialSeed = (seed ^ Math.imul(n, 0x9e3779b1) ^ Math.imul(i, 0x85ebca77)) >>> 0
    const start = performance.now()
    const result = spawnSync(executable, ['--once', n, Math.ceil(timeLimitMs), trialSeed, values.style].map(String), {
      encoding: 'utf8', timeout: Math.ceil(timeLimitMs) + 5000, maxBuffer: 1024 * 1024,
    })
    const duration = performance.now() - start
    durations.push(duration)

    const errors = []
    // Native time limits bound solver work. Wall time also includes process startup,
    // JSON output, and teardown; compilation and independent verification are excluded.
    if (result.error || result.signal || (result.status !== 0 && result.status !== 1)) {
      throw new Error(`Native generation failed: ${result.error?.message || result.stderr.trim() || result.signal || `exit ${result.status}`}`)
    }
    if (result.status === 1) {
      if (result.stdout.trim()) throw new Error('Native budget exhaustion unexpectedly emitted a puzzle')
      errors.push('generation budget exhausted')
    } else {
      const grid = JSON.parse(result.stdout)
      if (!Array.isArray(grid) || grid.length !== n * n
          || grid.some(clue => !Number.isInteger(clue) || clue < 0 || clue > n * n)) {
        throw new Error('Native generator returned a malformed clue grid')
      }
      const key = signature(grid)
      const clues = grid.filter(Boolean)
      const ones = clues.filter(clue => clue === 1).length
      if (values.style === 'no-ones' && ones > 0) errors.push('no-ones style emitted a 1')
      if (values.style === 'few-ones' && ones * 10 > clues.length) errors.push('few-ones style exceeded 10%')
      if (seen.has(key)) errors.push('matches an earlier generated puzzle')
      seen.add(key)
      generated.push(grid)

      const checked = spawnSync(executable, ['--verify', n, Math.ceil(timeLimitMs)].map(String), {
        input: grid.join(' ') + '\n', encoding: 'utf8',
        timeout: Math.ceil(timeLimitMs) + 5000, maxBuffer: 1024 * 1024,
      })
      if (checked.error || checked.signal || checked.status !== 0) {
        throw new Error(`Native verification failed: ${checked.error?.message || checked.stderr.trim() || checked.signal || `exit ${checked.status}`}`)
      }
      const verification = JSON.parse(checked.stdout)
      if (verification.status !== 'unique') {
        errors.push(`verification status: ${verification.status}`)
      } else {
        const invalidSolution = solutionError(n, grid, verification.solution)
        if (invalidSolution) errors.push(invalidSolution)
      }
    }
    failures += Number(errors.length > 0)
    console.log(`n=${n} trial=${i + 1}/${trials} seed=${trialSeed} ms=${duration.toFixed(1)} ${errors.join(', ') || 'ok'}`)
  }

  const ordered = durations.slice().sort((a, b) => a - b)
  const median = (ordered[Math.floor((ordered.length - 1) / 2)] + ordered[Math.floor(ordered.length / 2)]) / 2
  const p95 = ordered[Math.ceil(0.95 * ordered.length) - 1]
  console.log(`n=${n} passed=${trials - failures}/${trials} median=${median.toFixed(1)}ms p95=${p95.toFixed(1)}ms max=${ordered.at(-1).toFixed(1)}ms`)
  if (generated.length) console.table({ generated: describeBoards(n, generated) })
  return failures
}

console.log(`Nurikabe native C++ generation benchmark (style=${values.style}, seed=${seed}, limit=${timeLimitOverride === undefined ? 'size-based' : timeLimitOverride + 'ms'})`)
console.log('Timing: generation subprocess wall time, excluding compilation and the follow-up solution check.')
await withNativeGenerator(async executable => {
  for (const n of sizes) {
    if (await runTrials(executable, n)) process.exitCode = 1
  }
})
