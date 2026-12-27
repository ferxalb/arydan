// Runs `main` of one module for tooling/arm_lab.cmake and prints what it gives,
// or the trap. Uses nothing but the standard interface of WebAssembly.
import { readFileSync } from 'node:fs'
import { instantiate } from '../examples/portable/host.mjs'

const module = await instantiate(readFileSync(process.argv[2]))
const { trap, value } = module.call('main')
console.log(trap ? `E${trap.code} ${trap.start} ${trap.end}` : `${BigInt.asUintN(64, value)}`)
