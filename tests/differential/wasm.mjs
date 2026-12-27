// Runs the modules of a file that tests/differential/wasm.c wrote, each in an
// instance of its own and twice, and compares what main gives with the expected
// line. Uses nothing but the standard interface of WebAssembly.
import { readFileSync } from 'node:fs'
import { instantiate } from '../../examples/portable/host.mjs'

const file = readFileSync(process.argv[2])
let at = 0
let count = 0
while (at < file.length) {
  const size = file.readUInt32LE(at)
  const text = file.readUInt32LE(at + 4)
  const bytes = file.subarray(at + 8, at + 8 + size)
  const want = file.toString('latin1', at + 8 + size, at + 8 + size + text)
  at += 8 + size + text
  if (!WebAssembly.validate(bytes)) throw new Error(`module ${count} is not valid`)
  if (want === 'valid\n') {
    count++
    continue
  }
  const module = await instantiate(bytes)
  for (let time = 0; time < 2; time++) {
    const { trap, value } = module.call('main')
    const got = trap
      ? `E${trap.code} ${trap.start} ${trap.end}${trap.module ? ` m${trap.module - 1}` : ''}\n`
      : `${BigInt.asUintN(64, value)}\n`
    if (got !== want) throw new Error(`module ${count}: ${got} and not ${want}`)
  }
  count++
}
if (count < Number(process.argv[3])) throw new Error(`only ${count} modules`)
console.log(`modules that ran: ${count}`)
