import { resolve } from 'node:path'
import { compileNative, nativeExecutablePath } from './native.mjs'

const executable = await compileNative(nativeExecutablePath(resolve('build')))
console.log(executable)
