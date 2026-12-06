import { spawn } from 'node:child_process'
import { randomInt } from 'node:crypto'
import { mkdir, rename, rm, writeFile } from 'node:fs/promises'
import { basename, dirname, resolve } from 'node:path'
import { parseArgs } from 'node:util'
import { defaultGenerationTimeLimit, generationStyles, withNativeGenerator } from './native.mjs'

const { values } = parseArgs({
  options: {
    size: { type: 'string' },
    count: { type: 'string', default: '1' },
    seed: { type: 'string' },
    style: { type: 'string', default: 'mixed' },
    'time-limit-ms': { type: 'string' },
    output: { type: 'string', default: './nurikabe-pack.json' },
    help: { type: 'boolean', short: 'h' },
  },
})

if (values.help) {
  console.log('Usage: npm run generate -- --size 20 [--count 1] [--seed 1234] [--style STYLE] [--time-limit-ms 10000] [--output ./nurikabe-pack.json]')
  console.log(`Styles: ${generationStyles.join(', ')}`)
  process.exit(0)
}

const size = Number(values.size)
const count = Number(values.count)
const seed = values.seed === undefined ? randomInt(0x1_0000_0000) : Number(values.seed)
const timeLimit = values['time-limit-ms'] === undefined
  ? defaultGenerationTimeLimit(size)
  : Number(values['time-limit-ms'])
if (!Number.isInteger(size) || size < 5 || size > 30
    || !Number.isInteger(count) || count < 1 || count > 10_000
    || !Number.isInteger(seed) || seed < 0 || seed > 0xffff_ffff
    || !Number.isInteger(timeLimit) || timeLimit < 1 || timeLimit > 0x7fff_ffff) {
  throw new RangeError('Choose --size 5–30, --count 1–10000, a 32-bit unsigned --seed, and a positive --time-limit-ms')
}
if (!generationStyles.includes(values.style)) {
  throw new RangeError(`Choose --style from ${generationStyles.join(', ')}`)
}

function collectPack(executable) {
  const child = spawn(executable, [size, count, timeLimit, seed, values.style].map(String), {
    stdio: ['ignore', 'pipe', 'inherit'],
  })
  const chunks = []
  child.stdout.on('data', chunk => chunks.push(chunk))
  return new Promise((resolvePack, reject) => {
    child.once('error', reject)
    child.once('close', code => {
      if (code !== 0) {
        reject(new Error(`Generation stopped after ${chunks.length} output chunks (exit ${code ?? 'unknown'})`))
        return
      }
      try {
        const output = Buffer.concat(chunks).toString('utf8').trim()
        const puzzles = output ? output.split(/\r?\n/).map(line => JSON.parse(line)) : []
        if (puzzles.length !== count || puzzles.some(grid => !Array.isArray(grid)
          || grid.length !== size * size
          || grid.some(clue => !Number.isInteger(clue) || clue < 0 || clue > size * size))) {
          throw new Error(`The native generator returned ${puzzles.length} of ${count} valid grids`)
        }
        resolvePack(puzzles)
      } catch (error) {
        reject(error)
      }
    })
  })
}

const pack = await withNativeGenerator(async executable => {
  console.error(`Seed ${seed} · ${size}×${size} · ${values.style} · ${count} puzzle${count === 1 ? '' : 's'}`)
  return collectPack(executable)
})
const document = {
  format: 'nurikabe-generator/1',
  size,
  seed,
  style: values.style,
  puzzles: pack,
}
const json = `${JSON.stringify(document, null, 2)}\n`

if (values.output === '-') {
  process.stdout.write(json)
} else {
  const destination = resolve(values.output)
  const temporary = resolve(dirname(destination), `.${basename(destination)}.${process.pid}.tmp`)
  await mkdir(dirname(destination), { recursive: true })
  try {
    await writeFile(temporary, json, 'utf8')
    await rename(temporary, destination)
  } finally {
    await rm(temporary, { force: true })
  }
  console.log(destination)
}
