// A host for modules that `erydan build --backend wasm` makes. It uses only the
// standard WebAssembly interface, so the same file serves a browser, a server
// or a command line. The contract is docs/language/portable.md.
//
//   const app = await instantiate(bytes)
//   app.call('gcd', 21n, 14n)                      { value: 7n }
//   app.lend([input], [1024], (i, o) => ...)       buffers for one call

const ABI = 1

export async function instantiate(bytes) {
  const module = await WebAssembly.compile(bytes)
  if (WebAssembly.Module.imports(module).length) throw new Error('module asks for something')
  const { exports } = await WebAssembly.instantiate(module, {})
  if (exports['ery.abi']?.value !== ABI) throw new Error('module has another contract')
  const memory = exports.memory
  const record = exports['ery.trap'].value
  const base = exports['ery.exchange'].value
  const room = exports['ery.exchange_size'].value

  // Gives { value } or { trap }. A trap ends the call and not the module.
  function call(name, ...values) {
    const run = exports[`ery_${name}`]
    if (typeof run !== 'function') throw new Error(`module has no ${name}`)
    try {
      return { value: run(...values) }
    } catch (error) {
      if (!(error instanceof WebAssembly.RuntimeError)) throw error
      const view = new DataView(memory.buffer)
      const [code, start, end, module] = [0, 4, 8, 12].map((k) => view.getUint32(record + k, true))
      if (!code) throw error
      return { trap: { code, start, end, module } }
    }
  }

  // Copies the inputs in, makes room for the outputs and gives `use` a pair of
  // address and count for each. The memory is the host's only until it returns.
  function lend(inputs, outputs, use) {
    let at = base
    const take = (size) => {
      const from = at
      if (size > base + room - at) throw new RangeError('buffers exceed the exchange memory')
      at += (size + 7) & ~7
      return [from, size]
    }
    const given = inputs.map((input) => {
      const window = take(input.length)
      new Uint8Array(memory.buffer).set(input, window[0])
      return window
    })
    const wanted = outputs.map((size) => {
      const window = take(size)
      new Uint8Array(memory.buffer, ...window).fill(0)
      return window
    })
    return use(...given, ...wanted)
  }

  // A copy of what a function wrote.
  const read = ([from], count) => new Uint8Array(memory.buffer, from, count).slice()

  return { call, lend, read, room }
}

// The numbers of methods, in the order that WASI has them.
const METHODS = ['', 'GET', 'HEAD', 'POST', 'PUT', 'DELETE', 'CONNECT', 'OPTIONS', 'TRACE', 'PATCH']
const encoder = new TextEncoder()
const decoder = new TextDecoder()

function join(parts) {
  const all = new Uint8Array(parts.reduce((n, part) => n + part.length, 0))
  let at = 0
  for (const part of parts) {
    all.set(part, at)
    at += part.length
  }
  return all
}

// A request as one frame: 16 bytes, then target, headers and body.
export function encodeRequest({ method = 'GET', target = '/', headers = [], body = new Uint8Array() }) {
  const path = encoder.encode(target)
  const lines = join(headers.map(([name, value]) => {
    const [n, v] = [encoder.encode(name), encoder.encode(value)]
    if (n.length > 65535 || v.length > 65535) throw new RangeError('header is too long')
    return join([new Uint8Array(Uint16Array.of(n.length, v.length).buffer), n, v])
  }))
  const head = new DataView(new ArrayBuffer(16))
  head.setUint8(0, 1)
  head.setUint8(1, 1)
  head.setUint16(2, Math.max(METHODS.indexOf(method), 0), true)
  head.setUint32(4, path.length, true)
  head.setUint32(8, lines.length, true)
  head.setUint32(12, body.length, true)
  return join([new Uint8Array(head.buffer), path, lines, body])
}

export function decodeResponse(frame) {
  const head = new DataView(frame.buffer, frame.byteOffset, frame.length)
  if (frame.length < 16 || head.getUint8(0) !== 1 || head.getUint8(1) !== 2) throw new Error('no response')
  const first = 16 + head.getUint32(4, true)
  const body = first + head.getUint32(8, true)
  const headers = []
  for (let at = first; at < body;) {
    const [n, v] = [head.getUint16(at, true), head.getUint16(at + 2, true)]
    headers.push([decoder.decode(frame.subarray(at + 4, at + 4 + n)),
      decoder.decode(frame.subarray(at + 4 + n, at + 4 + n + v))])
    at += 4 + n + v
  }
  return { status: head.getUint16(2, true), headers, body: frame.subarray(body, body + head.getUint32(12, true)) }
}

// One request through `handle`. Gives { outcome, frame } or { trap }.
export function exchange(app, frame, room = 65536) {
  return app.lend([frame], [room], (input, output) => {
    const { trap, value } = app.call('handle', ...input, ...output)
    if (trap) return { trap }
    const outcome = Number(BigInt.asUintN(64, value) >> 32n)
    return { outcome, frame: app.read(output, Number(value & 0xffffffffn)) }
  })
}
