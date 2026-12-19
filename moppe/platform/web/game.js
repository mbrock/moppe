// The page's address carries the command line and the development
// switches: ?args=--seed+5+--graphics-quality+low&MOPPE_WEATHER=mist.

{
  const query = new URLSearchParams(location.search);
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

  Module['configureGame'] = () => {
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
  };
}
