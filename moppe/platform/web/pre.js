// Runs in the page before the program starts (Emscripten's --pre-js).
//
// The program's WebGPU device comes from here: acquiring one is
// asynchronous, and the SDL host wants it when it makes its window, so the
// program waits for Module.preinitializedWebGPUDevice, which NHAL takes up
// (moppe/nhal/webgpu/webgpu_device.cc).
//
// The page's address carries the command line and the development
// switches: ?args=--seed+5+--graphics-quality+low&MOPPE_WEATHER=mist.

{
  const query = new URLSearchParams(
    Module['allowQueryOptions'] === false ? '' : location.search);
  Module['arguments'] =
    (query.get('args') || '').split(/\s+/).filter((word) => word.length);

  // Keep the latest static lighting per building, independently of the
  // release URL. Each file has an eight-byte geometry and sampling key
  // checked in DrawList::Occlusion, then one darkness byte per vertex.
  // Start the read now. Nothing in startup waits for browser storage.
  const shades = new Map();
  let lighting;
  const slotLimit = (name) => {
    if (name === 'ao-depot.bin') return 512 * 1024;
    if (/^ao-(garage|launch|nasa|helipad|runway|sauna)\.bin$/.test(name) ||
        /^ao-summit-([0-9]|[12][0-9]|3[01])\.bin$/.test(name))
      return 128 * 1024;
    return 0;
  };
  const checksum = (bytes) => {
    let hash = 0x811c9dc5;
    for (let i = 0; i < bytes.length; i++)
      hash = Math.imul(hash ^ bytes[i], 0x01000193);
    return hash;
  };
  try {
    const open = indexedDB.open('moppe-lighting', 1);
    open.onerror = (event) => event.preventDefault();
    open.onupgradeneeded = () => {
      open.result.createObjectStore('shades', { keyPath: 'name' });
    };
    open.onsuccess = () => {
      const db = lighting = open.result;
      db.onerror = (event) => event.preventDefault();
      db.onversionchange = () => { db.close(); lighting = null; };
      db.onclose = () => { lighting = null; };
      try {
        const read = db.transaction('shades').objectStore('shades').getAll();
        read.onsuccess = () => {
          for (const row of read.result) {
            if (!row) continue;
            const { name, bytes, hash } = row;
            if (typeof name === 'string' && !shades.has(name) &&
                bytes instanceof Uint8Array && bytes.length > 8 &&
                bytes.length <= slotLimit(name) && checksum(bytes) === hash)
              shades.set(name, bytes);
          }
        };
      } catch {} // Private browsing or a database already closing.
    };
  } catch {} // Storage disabled. The workers still compute the same lighting.

  Module['moppeShadeFile'] = (path, vertices, save) => {
    const name = path.slice(path.lastIndexOf('/') + 1);
    const size = vertices + 8;
    if (!lighting || !vertices || size > slotLimit(name)) return;
    try {
      const old = shades.get(name);
      if (!save) {
        if (old?.length === size && !FS.analyzePath(path).exists)
          FS.writeFile(path, old);
        return;
      }
      const bytes = FS.readFile(path);
      if (bytes.length !== size) return;
      if (old?.length === size &&
          bytes.subarray(0, 8).every((v, i) => v === old[i])) return;
      const write = lighting.transaction('shades', 'readwrite');
      write.objectStore('shades').put({ name, bytes, hash: checksum(bytes) });
      shades.set(name, bytes);
    } catch {} // A missing file, unavailable store or full quota is a miss.
  };

  // One base map per origin. RasterCache validates the field hashes and
  // pixel checksum in C++. Keep its file opaque here, with a ceiling for
  // a 2048-square RGBA sheet and its header. Never wait for the read.
  const reliefLimit = 2048 * 2048 * 4 + 1024;
  const discardRelief = (path) => { try { FS.unlink(path); } catch {} };
  let reliefDb, relief;
  let mapRequested = false;
  try {
    const open = indexedDB.open('moppe-relief', 1);
    open.onerror = (event) => event.preventDefault();
    open.onupgradeneeded = () => open.result.createObjectStore('sheets');
    open.onsuccess = () => {
      const db = open.result;
      if (mapRequested) return db.close();
      db.onerror = (event) => event.preventDefault();
      db.onversionchange = () => { db.close(); reliefDb = relief = null; };
      db.onclose = () => { reliefDb = relief = null; };
      try {
        const read = db.transaction('sheets').objectStore('sheets').get(0);
        read.onerror = () => db.close();
        read.onsuccess = () => {
          if (mapRequested) return db.close();
          reliefDb = db;
          const bytes = read.result;
          if (bytes instanceof Uint8Array && bytes.length > 8 &&
              bytes.buffer.byteLength <= reliefLimit)
            relief = bytes;
        };
      } catch { db.close(); }
    };
  } catch {} // No storage. Paint without hashing the fields.

  Module['moppeOpenRelief'] = (previous) => {
    mapRequested = true;
    if (!reliefDb) return false;
    try {
      // Hand off the read buffer itself. A miss paints to a separate file.
      if (relief) FS.writeFile(previous, relief, { canOwn: true });
      return true;
    } catch {
      discardRelief(previous);
      return false;
    } finally { relief = null; }
  };
  Module['moppeCloseRelief'] = (previous, painted) => {
    discardRelief(previous);
    let bytes;
    try {
      const size = FS.stat(painted).size;
      if (!reliefDb || size <= 8 || size > reliefLimit) return;
      bytes = FS.readFile(painted);
    } catch { return; } // A cache hit writes nothing.
    finally { discardRelief(painted); }
    try {
      const write = reliefDb.transaction('sheets', 'readwrite');
      write.objectStore('sheets').put(bytes, 0);
    } catch {} // Full quota or store closed.
  };

  // Shows `message` over the canvas, for failures the player should see.
  Module['moppeFail'] = (message) => {
    console.error(message);
    if (Module['gardenFail']) {
      Module['gardenFail'](message);
      Module['_moppe_stop']?.();
      return;
    }
    // Later errors often describe the fallout from the first bad resource.
    if (document.getElementById('moppe-failure')) return;
    const note = document.createElement('div');
    note.id = 'moppe-failure';
    note.style.cssText =
      'position:fixed;left:1rem;bottom:1rem;right:1rem;z-index:10;' +
      'max-width:36rem;max-height:75vh;overflow:auto;overflow-wrap:anywhere;' +
      'padding:1rem;background:#10170f;color:#ffd9c2;' +
      'font:16px/1.5 system-ui,sans-serif;white-space:pre-wrap';
    note.textContent = message;
    document.documentElement.appendChild(note);
    document.exitPointerLock?.();
    Module['_moppe_stop']?.();
  };

  // Covers the page, its touch controls too, to say plainly that this
  // browser cannot draw the game and where it can be played instead.
  const unsupported = (reason) => {
    console.error(reason);
    if (Module['unsupported'])
      return Module['unsupported'](reason);
    for (const id of ['touch', 'status']) {
      const element = document.getElementById(id);
      if (element)
        element.style.display = 'none';
    }
    const card = document.createElement('div');
    card.id = 'moppe-unsupported';
    card.style.cssText =
      'position:fixed;inset:0;z-index:1000;display:flex;' +
      'align-items:center;justify-content:center;padding:1.5rem;' +
      'background:#10170f;color:#dcebdd;' +
      'font:16px/1.5 system-ui,sans-serif;text-align:left';
    const releases = 'https://github.com/mbrock/moppe/releases/latest';
    card.innerHTML =
      '<div style="max-width:32rem">' +
      '<h1 style="font-size:1.4rem;margin:0 0 .75rem">' +
      'Moppe needs WebGPU</h1>' +
      '<p style="margin:0 0 .75rem;color:#ffd9c2"></p>' +
      '<p style="margin:0 0 .75rem">It draws with WebGPU, which this ' +
      'browser or its graphics chip does not offer. It runs in Chrome or ' +
      'Edge on a laptop or desktop, in Safari 26 on a recent iPhone, ' +
      'iPad, or Mac, and in Chrome on Android 12 or newer with a recent ' +
      'phone.</p>' +
      '<p style="margin:0">Or download the game for Windows, macOS, or ' +
      'Linux: <a style="color:#9fd8a0" href="' + releases + '">' +
      releases.replace('https://', '') + '</a></p></div>';
    card.querySelector('p').textContent = reason;
    document.documentElement.appendChild(card);
  };

  const acquireDevice = async () => {
    if (!navigator.gpu)
      throw new Error('This browser has no WebGPU.');
    const adapter = await navigator.gpu.requestAdapter(
      { powerPreference: 'high-performance' });
    if (!adapter)
      throw new Error('WebGPU found no graphics adapter.');
    if (!adapter.features.has('float32-filterable'))
      throw new Error('This graphics adapter cannot filter 32-bit float ' +
                      'textures, which the terrain needs.');
    // Filtering the terrain's float textures is required; pass timings
    // are taken where offered.
    const features = ['float32-filterable', 'timestamp-query']
      .filter((feature) => adapter.features.has(feature));
    // The renderer's programs and buffers are sized for desktop GPUs, past
    // WebGPU's default limits; take what the adapter has.
    const limits = {};
    for (const limit of ['maxBufferSize', 'maxStorageBufferBindingSize',
                         'maxStorageBuffersPerShaderStage',
                         'maxSampledTexturesPerShaderStage',
                         'maxUniformBuffersPerShaderStage',
                         'maxDynamicUniformBuffersPerPipelineLayout',
                         'maxDynamicStorageBuffersPerPipelineLayout',
                         'maxTextureDimension2D'])
      limits[limit] = adapter.limits[limit];
    const device = await adapter.requestDevice(
      { requiredFeatures: features, requiredLimits: limits });
    const info = adapter.info;
    const gpu = info?.description || [info?.vendor, info?.architecture]
      .filter(Boolean).join(' ') || 'WebGPU';
    const stopped = (reason, detail) => {
      Module['moppeFail'](`Moppe stopped: ${reason} (${gpu}).\n\n` +
        'Try a smaller window and reload. On a laptop, select the ' +
        'high-performance GPU for your browser and restart it.' +
        (detail ? `\n\n${detail}` : ''));
    };
    device.addEventListener('uncapturederror', ({error}) => {
      stopped(error instanceof GPUOutOfMemoryError
        ? 'out of graphics memory' : 'WebGPU error', error.message);
    });
    device.lost.then((loss) => {
      if (loss.reason !== 'destroyed')
        stopped('lost the graphics device', loss.message);
    });
    return device;
  };

  Module['preRun'] = Module['preRun'] || [];
  Module['preRun'].push(() => {
    // A phone -- fingers and nothing to hover with -- has a screen of
    // three pixels a point, more than its GPU fills at ease or the eye
    // tells from two, so its drawable is two (docs/web.md); the address
    // can say otherwise.
    if (matchMedia('(pointer: coarse) and (hover: none)').matches)
      ENV['MOPPE_PIXELDENSITY'] = '2';
    // Give the compact browser world the same rideable network as the
    // desktop. Its route survey is packaged next to the land.
    ENV['MOPPE_ROUTE_GRAPH'] = '1';
    for (const [name, value] of query)
      if (name.startsWith('MOPPE_'))
        ENV[name] = value;
    if (ENV['MOPPE_VIDEO'] === 'canvas') {
      if (!globalThis.moppeFrame) delete ENV['MOPPE_VIDEO'];
      else if (globalThis.moppeControls) {
        ENV['MOPPE_CONTROL_FILE'] = '/take.txt';
        FS.writeFile('/take.txt', globalThis.moppeControls);
      }
    }
    addRunDependency('webgpu');
    acquireDevice().then(
      (device) => {
        Module['preinitializedWebGPUDevice'] = device;
        removeRunDependency('webgpu');
      },
      (error) => unsupported(error.message));
  });
}
