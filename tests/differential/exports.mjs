// Calls the exports of tests/fixtures/portable.ery as a host does that makes
// every mistake it can: windows at and beyond the ends of the exchange memory,
// lent twice, too long, narrow numbers with other bits set. No mistake may reach
// memory of the module, and after each the next call has to be as good as new.
import { readFileSync } from 'node:fs'
import { instantiate } from '../../examples/portable/host.mjs'

const bytes = readFileSync(process.argv[2])
const { exports } = await WebAssembly.instantiate(await WebAssembly.compile(bytes), {})
const app = await instantiate(bytes)
const base = exports['ery.exchange'].value
const room = exports['ery.exchange_size'].value
const end = base + room
const record = exports['ery.trap'].value
let checks = 0

function same(got, want, what) {
  checks++
  const text = (x) => JSON.stringify(x, (_, v) => (typeof v === 'bigint' ? `${v}n` : v))
  if (text(got) !== text(want)) throw new Error(`${what}: ${text(got)} and not ${text(want)}`)
}
const value = (v) => ({ value: v })
const trap = (code) => ({ trap: { code, start: 0, end: 0, module: 0 } })
const run = (name, ...values) => {
  try {
    return value(exports[`ery_${name}`](...values))
  } catch (error) {
    const [code, start, last, module] = new Uint32Array(exports.memory.buffer, record, 4)
    return { trap: { code, start, end: last, module } }
  }
}
const memory = () => new Uint8Array(exports.memory.buffer)

same(Object.keys(exports).sort(), ['ery.abi', 'ery.exchange', 'ery.exchange_size', 'ery.trap',
  'ery_apart', 'ery_boxes', 'ery_fill', 'ery_flip', 'ery_main', 'ery_narrow', 'ery_nothing',
  'ery_sum', 'ery_wide', 'memory'], 'exports')
same(exports['ery.abi'].value, 1, 'version')
same(room, 1 << 20, 'exchange memory')
same(run('main'), value(9n), 'main')

// Whole windows, empty ones, and ends.
memory().fill(0, base, end)
memory().set([1, 2, 250], base)
memory().set([5, 7], end - 2)
same(run('sum', base, 3), value(253n), 'sum')
same(run('sum', end - 2, 2), value(12n), 'the last bytes')
same(run('sum', base, room), value(265n), 'all of it')
for (const at of [0, 16, base, end, end + 1, -1]) same(run('sum', at, 0), value(0n), 'nothing')
for (const [at, count] of [[0, 1], [16, 16], [base - 1, 1], [base - 1, 2], [end, 1], [end - 1, 2],
  [base + 1, room], [-1, 1], [-1, 2], [0x7fffffff, 2]]) same(run('sum', at, count), trap(411), `${at} ${count}`)
for (const count of [(1 << 20) + 1, 0x7fffffff, -1]) same(run('sum', base, count), trap(410), `${count} elements`)
same(run('sum', base, 1), value(1n), 'after traps')

// Elements of four bytes: the count is of elements, and any address will do.
same(run('fill', base + 1, 2, 0x01020304), value(undefined), 'fill')
same([...memory().subarray(base, base + 10)], [1, 4, 3, 2, 1, 4, 3, 2, 1, 0], 'filled')
same(run('fill', base, room / 4, 0), value(undefined), 'fill all')
same(run('fill', base, room / 4 + 1, 0), trap(411), 'one element more')
same(run('fill', base + 1, room / 4, 0), trap(411), 'one byte more')

// An exclusive window overlaps no other, and shared ones may.
same(run('apart', base, 4, base + 4, 4), value(8n), 'beside')
same(run('apart', base + 4, 4, base, 4), value(8n), 'before')
same(run('apart', base, 4, base + 2, 0), value(4n), 'an empty one within')
for (const [a, n, b, m] of [[0, 4, 3, 4], [3, 4, 0, 4], [0, 8, 2, 2], [2, 2, 0, 8], [0, 1, 0, 1]])
  same(run('apart', base + a, n, base + b, m), trap(411), 'overlap')

// Narrow numbers count by their low bits, and come back as numbers of JavaScript.
same(run('narrow', 0x1ff, -1), value(254), 'u8 and i8')
same(run('narrow', 1, 0x17f), value(128), 'u8 and i8')
same(run('flip', 2), value(1), 'bool')
same(run('flip', 3), value(0), 'bool')
same(run('wide', -1n, -(1n << 63n)), value((1n << 63n) - 1n), 'u64 and i64')
same(run('nothing'), value(undefined), 'nothing')

// Buffers of regions start anew after a trap in the middle of one.
for (let time = 0; time < 40; time++) {
  same(run('boxes', 1000000n, 0), value(1000000n), 'boxes')
  same(run('boxes', 1000000n, 1).trap?.code, 402, 'trap within a region')
  same(run('boxes', 1048577n, 0).trap?.code, 405, 'budget')
}

// The host of the example says the same, and keeps to the room there is.
same(app.call('narrow', 200, 1), value(201), 'host')
let refused = false
try {
  app.lend([new Uint8Array(room)], [1], () => 0)
} catch (error) {
  refused = error instanceof RangeError
}
same(refused, true, 'too much for the exchange memory')
console.log(`calls that were checked: ${checks}`)
