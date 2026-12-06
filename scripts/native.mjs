import { execFile } from 'node:child_process'
import { mkdtemp, mkdir, rm } from 'node:fs/promises'
import { tmpdir } from 'node:os'
import { dirname, join } from 'node:path'
import { fileURLToPath } from 'node:url'
import { promisify } from 'node:util'

const run = promisify(execFile)
const sourceDirectory = fileURLToPath(new URL('../src/', import.meta.url))

export const generationStyles = ['mixed', 'balanced', 'few-ones', 'no-ones', 'no-small-clues', 'no-two-three', 'many-large', 'many-threes', 'many-small', 'wide-sea', 'extremes', 'edge-clues', 'open-center', 'corner-clues']

export function defaultGenerationTimeLimit(size) {
  return size > 20 ? 120_000 : 10_000
}

export function nativeExecutablePath(directory) {
  return join(directory, process.platform === 'win32' ? 'nurikabe.exe' : 'nurikabe')
}

export async function compileNative(executable) {
  await mkdir(dirname(executable), { recursive: true })
  const sources = ['main.cpp', 'solver.cpp', 'generator.cpp']
    .map(name => join(sourceDirectory, name))
  try {
    await run(process.env.CXX || 'c++', [
      '-std=c++17', '-O3', '-DNDEBUG', ...sources, '-o', executable,
    ], { maxBuffer: 8 * 1024 * 1024 })
  } catch (error) {
    throw new Error(`C++17 build failed: ${error.stderr?.trim() || error.message}`)
  }
  return executable
}

export async function withNativeGenerator(callback) {
  const directory = await mkdtemp(join(tmpdir(), 'nurikabe-generator-'))
  try {
    const executable = await compileNative(nativeExecutablePath(directory))
    return await callback(executable)
  } finally {
    await rm(directory, { recursive: true, force: true })
  }
}
