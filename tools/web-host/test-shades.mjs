// Run the game's actual pre-js with a fresh memory file system per visit.
// The browser store answers when the test lets it, including after a bake.
import assert from "node:assert/strict"
import { readFileSync } from "node:fs"
import vm from "node:vm"

const web = new URL("../../moppe/platform/web/", import.meta.url)
const pre = new vm.Script(readFileSync(new URL("pre.js", web), "utf8"))
const game = new vm.Script(readFileSync(new URL("game.js", web), "utf8"))
const storage = new Map()
const sheets = new Map()
const previous = "/tmp/moppe-relief.previous"
const painted = "/tmp/moppe-relief.bin"
let mapWrites = 0
const slot = "ao-depot.bin"
const path = "/temp/" + slot
const bake = key => Uint8Array.of(key, 0, 0, 0, 0, 0, 0, 0, 10, 55, 204)

function visit(mode = "normal") {
  const files = new Map()
  const FS = {
    analyzePath: key => ({ exists: files.has(key) }),
    writeFile: (key, bytes, opts) =>
      files.set(key, opts?.canOwn ? bytes : bytes.slice()),
    readFile: key => files.get(key).slice(),
    stat: key => ({ size: files.get(key).length }),
    unlink: key => files.delete(key),
  }
  const read = { result: structuredClone([...storage.values()]) }
  const store = {
    getAll: () => read,
    put(row) {
      if (mode === "full") throw new Error("Quota exceeded")
      storage.set(row.name, structuredClone(row))
    },
  }
  const open = {
    result: { transaction: () => ({ objectStore: () => store }) },
  }
  const sheet = { result: structuredClone(sheets.get(0)) }
  const maps = {
    get: key => { assert.equal(key, 0); return sheet },
    put(bytes, key) {
      if (mode === "full") throw new Error("Quota exceeded")
      sheets.set(key, structuredClone(bytes))
      mapWrites++
    },
  }
  const relief = {
    result: { transaction: () => ({ objectStore: () => maps }), close() {} },
  }
  const opened = []
  const indexedDB = {
    open(name) {
      opened.push(name)
      if (mode === "blocked") throw new Error("Storage disabled")
      return name === "moppe-relief" ? relief : open
    },
  }
  const Module = {}
  const context = vm.createContext({
    Module, FS, indexedDB, location: { search: "" }, ENV: {},
    URLSearchParams, Uint8Array,
  })
  pre.runInContext(context)
  assert.deepEqual(opened, [])
  game.runInContext(context)
  assert.deepEqual(opened, ["moppe-lighting", "moppe-relief"])
  Module.configureGame()
  assert.equal(context.ENV.MOPPE_ROUTE_GRAPH, "1")
  function finish() { read.onsuccess(); sheet.onsuccess() }
  if (mode !== "blocked") {
    open.onsuccess()
    relief.onsuccess()
    if (mode !== "slow") finish()
  }
  return {
    files,
    openMap: () => Module.moppeOpenRelief(previous),
    closeMap(bytes) {
      if (bytes) files.set(painted, bytes)
      Module.moppeCloseRelief(previous, painted)
    },
    restore: (size = 3) => Module.moppeShadeFile(path, size, false),
    save(bytes, key = path) {
      files.set(key, bytes)
      Module.moppeShadeFile(key, bytes.length - 8, true)
    },
    finish,
  }
}

for (const mode of ["blocked", "full"]) {
  const page = visit(mode)
  page.restore()
  assert.equal(page.files.size, 0)
  page.save(bake(1))
  assert.equal(storage.size, 0)
}

const cold = visit()
cold.save(bake(1), "/temp/other.bin")
cold.save(bake(1), "/temp/ao-summit-32.bin")
cold.save(new Uint8Array(512 * 1024 + 1))
assert.equal(storage.size, 0)
cold.save(bake(1))
assert.deepEqual([...storage.keys()], [slot])
assert.deepEqual(Object.keys(storage.get(slot)).sort(),
  ["bytes", "hash", "name"])

const warm = visit()
warm.restore(4)
assert.equal(warm.files.size, 0)
warm.restore()
assert.deepEqual(warm.files.get(path), bake(1))

const slow = visit("slow")
slow.restore()
assert.equal(slow.files.size, 0)
slow.save(bake(2))
slow.finish()
slow.files.clear()
slow.restore()
assert.deepEqual(slow.files.get(path), bake(2))
assert.equal(storage.size, 1)

storage.get(slot).bytes[9] ^= 1
const corrupted = visit()
corrupted.restore()
assert.equal(corrupted.files.size, 0)

// The C++ base-relief test checks the identity and checksum. The page
// only sees the previous file and whatever the painter has replaced.
assert.equal(visit("blocked").openMap(), false)
const full = visit("full")
assert.equal(full.openMap(), true)
full.closeMap(bake(5))
assert.equal(full.files.size, 0)
assert.equal(sheets.size, 0)

const first = visit()
assert.equal(first.openMap(), true)
assert.equal(first.files.size, 0)
first.closeMap(bake(6))
assert.equal(first.files.size, 0)
assert.equal(mapWrites, 1)

const cached = visit()
assert.equal(cached.openMap(), true)
assert.deepEqual(cached.files.get(previous), bake(6))
cached.closeMap()
assert.equal(cached.files.size, 0)
assert.equal(mapWrites, 1)

const late = visit("slow")
assert.equal(late.openMap(), false)
late.finish()
assert.equal(late.files.size, 0)
assert.equal(mapWrites, 1)
const changed = visit()
assert.equal(changed.openMap(), true)
changed.closeMap(bake(7))
assert.equal(changed.files.size, 0)
assert.equal(mapWrites, 2)
assert.equal(sheets.size, 1)
assert.deepEqual(sheets.get(0), bake(7))

const oversized = new Uint8Array(2048 * 2048 * 4 + 1025)
sheets.set(0, oversized)
const rejected = visit()
assert.equal(rejected.openMap(), true)
assert.equal(rejected.files.size, 0)
rejected.closeMap(oversized)
assert.equal(rejected.files.size, 0)
assert.equal(mapWrites, 2)
