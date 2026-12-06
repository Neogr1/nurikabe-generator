import { readFile } from 'node:fs/promises'
import { parseArgs } from 'node:util'
import { spawnSync } from 'node:child_process'
import { defaultGenerationTimeLimit, withNativeGenerator } from './native.mjs'

const { values } = parseArgs({
  options: {
    input: { type: 'string', default: './nurikabe-pack.json' },
    size: { type: 'string' },
    'time-limit-ms': { type: 'string' },
    'max-nodes': { type: 'string' },
    help: { type: 'boolean', short: 'h' },
  },
})

if (values.help) {
  console.log('Usage: npm run verify -- --input ./nurikabe-pack.json [--time-limit-ms 10000] [--max-nodes 1000000]')
  process.exit(0)
}

async function readInput(path) {
  if (path !== '-') return readFile(path, 'utf8')
  let contents = ''
  for await (const chunk of process.stdin) contents += chunk
  return contents
}

const document = JSON.parse(await readInput(values.input))
const size = document?.format === 'nurikabe-generator/1' ? document.size : Number(values.size)
const puzzles = document?.format === 'nurikabe-generator/1' ? document.puzzles : document?.puzzles
if (!Number.isInteger(size) || size < 1 || size > 30 || !Array.isArray(puzzles) || !puzzles.length) {
  throw new TypeError('Input must contain a size from 1 to 30 and a nonempty puzzles array')
}
if (values['size'] !== undefined && Number(values.size) !== size) {
  throw new RangeError('--size does not match the size in the input file')
}
if (puzzles.some(grid => !Array.isArray(grid) || grid.length !== size * size
  || grid.some(clue => !Number.isInteger(clue) || clue < 0 || clue > size * size))) {
  throw new TypeError(`Each clue grid must contain ${size * size} integers between 0 and ${size * size}`)
}

const timeLimit = values['time-limit-ms'] === undefined
  ? defaultGenerationTimeLimit(size)
  : Number(values['time-limit-ms'])
const maxNodes = values['max-nodes'] === undefined ? undefined : Number(values['max-nodes'])
if (!Number.isInteger(timeLimit) || timeLimit < 0 || timeLimit > 0x7fff_ffff
  || (maxNodes !== undefined && (!Number.isInteger(maxNodes) || maxNodes < 0 || maxNodes > 0x7fff_ffff))) {
  throw new RangeError('Choose a nonnegative integer verification time limit and optional node limit')
}

const report = await withNativeGenerator(async executable => {
  const args = ['--verify', String(size), String(timeLimit)]
  if (maxNodes !== undefined) args.push(String(maxNodes))
  const result = spawnSync(executable, args, {
    input: `${puzzles.map(grid => grid.join(' ')).join('\n')}\n`,
    encoding: 'utf8',
    timeout: Math.max(30_000, timeLimit * puzzles.length + 5_000),
    maxBuffer: 64 * 1024 * 1024,
  })
  if (result.error || result.signal || result.status !== 0) {
    throw new Error(`Native verification failed: ${result.error?.message || result.stderr.trim() || result.signal || `exit ${result.status}`}`)
  }
  const proofs = result.stdout.trim().split(/\r?\n/).map(line => JSON.parse(line))
  if (proofs.length !== puzzles.length) throw new Error(`Received ${proofs.length} proofs for ${puzzles.length} grids`)
  return {
    size,
    puzzles: proofs.map(({ status, solution }, index) => ({ index: index + 1, status, solution })),
  }
})
process.stdout.write(`${JSON.stringify(report, null, 2)}\n`)
if (report.puzzles.some(({ status }) => status !== 'unique')) process.exitCode = 1
