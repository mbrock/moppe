# Dārzs in the browser

Run `make garden-web-serve` with the [browser toolchain](web.md) and open
<http://localhost:8080/>. Choose **Try an example** to explore the cottage,
or draw a property. A reload opens the same local library. For a build
without a server use `make garden-web`. The output is
`build-web/moppe-garden.html` together with its JS, WASM and data files.
No land bake is needed. A WebGPU browser needs HTTPS or localhost.

## Walk, plan and share

In **Garden**, click to walk, double-click to run and drag to turn.
Click a bed to sow or mulch it. Click the hose on its rack to take it,
then click a tap to connect it. The wheel stays linked to the object
while you choose. The gardener walks there before doing the work.
Right-click open ground to grow, build, measure or check sunlight there.
Right-click or Escape backs out. On a touchscreen, tap an object, hold
on open ground or pinch to zoom. Switch to **Plan** to move items,
compare layouts or see the whole water system (`U`).

Click the gardener and choose **Change avatar** to walk as Cecilia,
Marcel, the hiker or the gardener. Press `7` to cycle through them.

Under **Layouts**, download a layout and import it in another browser
with the same property. Import makes a separate copy. A layout carries
the property ID and proposals. It depends on the site's terrain,
buildings and other fixed features. For layouts, PDF sheets and CSV
exports, select the file name in the dialog to start the download.

Individual links open one managed plot with its own examples. The
library and each link have distinct IndexedDB stores on this origin.
An edit saves in that browser. Sending someone the same link gives
them the original garden and their own edits. Keep the plot ID and
route stable when improving the survey. A new hostname, route, device
or profile starts with fresh storage. Download valued designs before
clearing browser data or switching devices.

## Stage a static site

```sh
make garden-web
tools/package-garden-web /tmp/darzs-public
```

The destination must be new. This produces the planner and the fictional
example at the root. Serve that folder as a site at the origin root.
The packer includes only the planner's build products. A build tree can
also contain developer tools and the game.

To add a garden, keep an inventory *outside the checkout* beside the
[managed project](garden-surveys.md). For example this short inventory
describes a project with an unmeasured plot and one layout. Substitute
the SHA-256 digests of the approved files.

```json
{
  "demo-path": {
    "directory": "Cottage",
    "files": {
      "site/plot.txt": "<digest>",
      "design.garden": "<digest>"
    }
  }
}
```

Use one entry for each desired path. Include the active survey's
`site/surveys/<revision>/survey.txt`, its referenced data, credits,
runtime meshes, textures, and any desired `Examples/*.garden`. Include
the fixed-feature file if the plot has one. Only listed files are
packed and a changed digest stops the build. Check the contents of
the files too. A survey can include exact locations and a house model.

```sh
tools/package-garden-web --config /path/to/inventory.json /tmp/darzs-site
MOPPE_WEB_HOST=127.0.0.1 MOPPE_WEB_HOME=index.html \
  MOPPE_WEB_DIR=/tmp/darzs-site bun run tools/serve-web.ts
```

For a Swedish ground-profile map, add `"levels": true` alongside `"files"`
in the desired inventory entry. Install Bun, NumPy and Pillow. List the
active survey manifest and its finest grid's `.height` and `.rgb` files;
include `trees.txt` for crowns. Each package rebuilds `<route>/mat/` from
these reviewed inputs. Link to it from the site's landing page two levels
above, for example `<a href="./spela/mat/">Mät höjdskillnader</a>`.
The page needs neither WebGPU nor the game. It includes private terrain,
so give it the same access rules as the plot. Test the profile calculations
with `bun test garden/web/levels/profile.test.ts`.

Use `--compact` with NumPy for better compression of large height,
colour and vertex arrays. Each file is split into individually compressed
parts. The browser reverses the filter, validates the byte count and hash,
and mounts the original files for the C++ reader.

Deploy the staged folder as static assets. Serve directory indexes and
return 404 for absent paths. Avoid a catch-all SPA fallback. Keep
`index.html` and `garden.json` revalidating. The application version
directory and survey parts have content hashes. Preserve the compressed
parts as opaque bytes and serve WASM as `application/wasm`. On Cloudflare
Workers Static Assets use `auto-trailing-slash` and `not_found_handling =
"none"`. Set `Referrer-Policy: no-referrer` and `X-Robots-Tag: noindex`.
A path is unlisted. Anyone with the full URL can retrieve its contents.

## How it fits together

[Studio](../garden/studio.cc) runs on the same SDL host, WebGPU device,
shaders, renderer, sound engine and game loop as Moppe. The browser owns
the frame loop and the host keeps the game alive until it ends.
[The page](../garden/web/shell.html) handles loading, storage errors
and downloads. It has no garden model, picker or drawing implementation.
The standard game URL options are disabled on these pages.

[Storage](../garden/web/storage.js) checks the in-memory tree after a
write, rename or removal. Survey binaries remain immutable. An edit,
including the last layout pointer, commits in one transaction with a
revision check. If another tab has saved, the older tab warns and can
still download its layout. When the page hides during a save, it tries
to copy pending changes to localStorage for recovery on the next visit.
Large files may exceed its quota. Wait for **Saved in this browser**
before closing the tab to be sure the transaction finished.

The [solar sampler](../garden/sun.cc)
evaluates the same cells and time intervals in small batches between
frames on web. A requested print waits for its study.
