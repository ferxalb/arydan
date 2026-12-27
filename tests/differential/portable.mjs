// Gives requests to `handle` of examples/portable/service.ery as WebAssembly
// and writes two files: the requests, each behind its length and the room for
// the answer, and for each what came back, as eight bytes and the whole room.
// tests/differential/portable.c makes the second file with native code. A few
// answers are written out here, so that both cannot be wrong alike.
import { readFileSync, writeFileSync } from 'node:fs'
import { decodeResponse, encodeRequest, exchange, instantiate } from '../../examples/portable/host.mjs'

const [, , module, requests, answers] = process.argv
const app = await instantiate(readFileSync(module))
const utf8 = (text) => new TextEncoder().encode(text)
const post = (target, body, headers = []) => encodeRequest({ method: 'POST', target, headers, body: utf8(body) })

const known = [
  [encodeRequest({ target: '/health' }), 200, 'ok'],
  [post('/health', ''), 405, 'use GET'],
  [post('/sum', '1,2,39'), 200, '{"count":3,"sum":42}'],
  [post('/sum', ''), 200, '{"count":0,"sum":0}'],
  [post('/sum', '18446744073709551615'), 200, '{"count":1,"sum":18446744073709551615}'],
  [post('/sum', '18446744073709551615,1'), 422, 'not a list of numbers'],
  [post('/sum', '18446744073709551616'), 422, 'not a list of numbers'],
  [post('/sum', '1,,2'), 422, 'not a list of numbers'],
  [encodeRequest({ target: '/sum' }), 405, 'use POST'],
  [post('/echo', 'as it was \u00e9', [['Content-Type', 'text/x-test']]), 200, 'as it was \u00e9'],
  [encodeRequest({ target: '/other' }), 404, 'nothing here'],
  [encodeRequest({ target: '' }), 404, 'nothing here'],
]
for (const [frame, status, body] of known) {
  const { outcome, frame: answer } = exchange(app, frame)
  const got = decodeResponse(answer)
  const text = new TextDecoder().decode(got.body)
  if (outcome || got.status !== status || text !== body) throw new Error(`${status} ${body}: ${got.status} ${text}`)
}
const type = decodeResponse(exchange(app, known[9][0]).frame).headers
if (JSON.stringify(type) !== '[["content-type","text/x-test"]]') throw new Error('headers')

const all = known.map(([frame]) => [frame, 4096])
const whole = post('/echo', 'x'.repeat(100), [['a', 'b'], ['content-type', 'c']])
for (let room = 0; room < 160; room++) all.push([whole, room]) // an answer that does not fit
for (let n = 0; n <= whole.length; n++) all.push([whole.subarray(0, n), 256]) // cut
for (let k = 0; k < 60; k++) { // and changed
  for (const v of [0, 1, 128, 255]) {
    const frame = whole.slice()
    frame[k] ^= v
    all.push([frame, 256])
  }
}
let seed = 1
const random = (n) => (seed = (seed * 48271) % 0x7fffffff) % n
for (let k = 0; k < 400; k++) {
  const digits = Array.from({ length: random(60) }, () => '0123456789,,'[random(12)]).join('')
  all.push([post('/sum', digits), 128])
}
all.push([post('/echo', 'y'.repeat(300000)), 400000])

const length = (n) => new Uint8Array(Uint32Array.of(n).buffer)
const asked = []
const given = []
for (const [frame, room] of all) {
  asked.push(length(frame.length), length(room), frame)
  app.lend([frame], [room], (input, output) => {
    const { trap, value } = app.call('handle', ...input, ...output)
    if (trap) throw new Error(`E${trap.code} ${trap.start} ${trap.end}`)
    given.push(new Uint8Array(BigUint64Array.of(value).buffer), app.read(output, room))
  })
}
writeFileSync(requests, Buffer.concat(asked))
writeFileSync(answers, Buffer.concat(given))
console.log(`requests: ${all.length}`)
