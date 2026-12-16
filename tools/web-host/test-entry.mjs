// Test the shipped launcher under a Pages path and a standalone root.
// Only the small browser surface the launcher uses is simulated.
import assert from "node:assert/strict"
import { createHash } from "node:crypto"
import { readFileSync } from "node:fs"
import { join } from "node:path"
import vm from "node:vm"

const site = process.argv[2]
const read = name => readFileSync(join(site, name), "utf8")
const module = /<script type="module">([\s\S]*?)<\/script>/
const launcher = read("index.html").match(module)[1]
const info = JSON.parse(read("version.json"))
const shell = read("releases/" + info.release + "/moppe.html")
const setup = shell.match(/<script>([\s\S]*?)<\/script>/)[1]
const sri = value => "sha256-" + createHash("sha256").update(value).digest("base64")

for (const path of ["/", "/moppe/play/", "/moppe/play/index.html"]) {
  const href = "https://example.test" + path + "?MOPPE_HUD=debug&args=--seed+1#tour"
  const root = new URL(".", href)
  const base = new URL("releases/" + info.release + "/", root)
  let lookups = 0, mounted = 0, offline = path.endsWith("index.html")
  const nodes = { loading: {}, retry: {}, canvas: {}, status: {} }
  const doc = {
    documentElement: { dataset: {} },
    getElementById: name => nodes[name],
    createElement: () => ({ setAttribute(key, value) { this[key] = value } }),
    head: { replaceChildren(first) { doc.baseURI = first.href } },
    body: { replaceChildren() {} },
    scripts: [
      { attributes: [], textContent: setup, hasAttribute: () => false,
        replaceWith(script) { vm.runInContext(script.textContent, context) } },
      { attributes: [{ name: "src", value: "moppe.js" }], hasAttribute: () => true,
        replaceWith(script) {
          mounted++
          const bytes = read("releases/" + info.release + "/moppe.js")
          assert.equal(script.integrity, sri(bytes))
          assert.equal(new URL(script.src, doc.baseURI).href, base + "moppe.js")
        } }
    ],
  }
  const context = vm.createContext({
    URL, btoa, AbortSignal, document: doc, location: Object.freeze({ href }),
    console: { info() {}, warn() {} }, setTimeout: fn => queueMicrotask(fn),
    DOMParser: class {
      parseFromString(text) {
        assert.equal(text, shell)
        return { ...doc, head: { childNodes: [] }, body: { childNodes: [] },
          querySelector: () => true }
      }
    },
    fetch(url, options) {
      assert.equal(options.cache, "no-store")
      assert.ok(url.searchParams.has("check"))
      if (url.pathname === root.pathname + "version.json") {
        ++lookups
        if (offline) return { ok: false, status: 503 }
        const fresh = lookups > 1
        return { ok: true, json: () => fresh ? info :
          { ...info, release: "111111111111-1111111111111111" } }
      }
      if (!url.href.startsWith(base.href)) return { ok: false, status: 404 }
      assert.equal(url.pathname, base.pathname + "moppe.html")
      assert.equal(options.integrity, sri(shell))
      return { ok: true, text: () => shell }
    },
  })
  context.window = context
  await vm.runInContext(launcher, context)
  if (offline) {
    assert.equal(lookups, 3)
    assert.equal(mounted, 0)
    assert.equal(nodes.retry.hidden, false)
    offline = false
    lookups = 0
    await nodes.retry.onclick()
  }
  assert.equal(lookups, 2)
  assert.equal(mounted, 1)
  assert.equal(nodes.retry.hidden, true)
  assert.equal(doc.documentElement.dataset.moppeCommit, info.commit)
  assert.equal(context.Module.canvas, nodes.canvas)
  for (const asset of ["moppe.wasm", "moppe.data"])
    assert.equal(context.Module.locateFile(asset), base + asset)
  assert.equal(new URL("moppe-refine-worker.js", doc.baseURI).href,
    base + "moppe-refine-worker.js")
}
