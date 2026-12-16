// Run the game's actual pre-js with a fresh memory file system per visit.
// The browser store answers when the test lets it, including after a bake.
import assert from "node:assert/strict"
import { readFileSync } from "node:fs"
import vm from "node:vm"

const source = new URL("../../moppe/platform/web/pre.js", import.meta.url)
const pre = new vm.Script(readFileSync(source, "utf8"))
const storage = new Map()
const slot = "ao-depot.bin"
const path = "/temp/" + slot
const bake = key => Uint8Array.of(key, 0, 0, 0, 0, 0, 0, 0, 10, 55, 204)

function visit(mode = "normal") {
  const files = new Map()
  const FS = {
    analyzePath: key => ({ exists: files.has(key) }),
    writeFile: (key, bytes) => files.set(key, bytes.slice()),
    readFile: key => files.get(key).slice(),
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
  const indexedDB = {
    open() {
      if (mode === "blocked") throw new Error("Storage disabled")
      return open
    },
  }
  const Module = {}
  pre.runInNewContext({
    Module, FS, indexedDB, location: { search: "" },
    URLSearchParams, Uint8Array,
  })
  if (mode !== "blocked") open.onsuccess()
  if (mode !== "blocked" && mode !== "slow") read.onsuccess()
  return {
    files,
    restore: (size = 3) => Module.moppeShadeFile(path, size, false),
    save(bytes, key = path) {
      files.set(key, bytes)
      Module.moppeShadeFile(key, bytes.length - 8, true)
    },
    finish: () => read.onsuccess(),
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
