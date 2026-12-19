// MEMFS is the application's working tree. IndexedDB holds only what the
// visitor changed. In particular a first visit never copies all the survey
// geometry into browser storage. The files are the same ones desktop opens.
{
  const open = name => new Promise((resolve, reject) => {
    const req = indexedDB.open(name, 1);
    req.onupgradeneeded = () => req.result.createObjectStore('files');
    req.onerror = req.onblocked = () => reject(Error('Storage unavailable'));
    req.onsuccess = () => resolve(req.result);
  });

  // One transaction sees one coherent save, including last-layout.txt.
  // The empty key is the revision, checked inside the same transaction so
  // a stale tab cannot silently replace a newer plan.
  const read = db => new Promise((resolve, reject) => {
    const saved = new Map();
    const tx = db.transaction('files');
    tx.onabort = () => reject(tx.error);
    tx.oncomplete = () => resolve(saved);
    const req = tx.objectStore('files').openCursor();
    req.onsuccess = () => {
      const row = req.result;
      if (!row) return;
      saved.set(row.key, row.value);
      row.continue();
    };
  });

  const writable = path =>
    !/^[^/]+\/(exports|review|Plans|site\/surveys)(\/|$)/.test(path);
  const output = path =>
    /^[^/]+\/(exports|review|Plans)\/.+\.(csv|png|pdf|garden)$/.test(path);

  // The editor replaces files atomically. An inode change also catches
  // consecutive writes of the same size within one clock tick.
  function snapshot(root, downloads) {
    const state = new Map();
    function visit(dir) {
      for (const name of FS.readdir(root + '/' + dir)) {
        if (name.startsWith('.')) continue;
        const path = dir + name;
        if (path.endsWith('/site/surveys')) continue;
        const file = root + '/' + path;
        const stat = FS.lstat(file);
        if (FS.isDir(stat.mode)) {
          visit(path + '/');
        } else if (FS.isFile(stat.mode)) {
          if (writable(path))
            state.set(path, [stat.ino, stat.size, +stat.mtime].join('/'));
          else if (output(path)) {
            downloads.push({name, bytes: FS.readFile(file)});
            FS.unlink(file);
          }
        }
      }
    }
    visit('');
    return state;
  }

  Module['openLibrary'] = async (root, scope, local, write) => {
    let store, current, saving = false, revision = 0;
    const warn = message => {
      store?.close();
      store = null;
      Module['storageWarning'](message);
    };
    const unavailable = () => warn(
      'Browser storage is unavailable. Changes last only in this tab.');
    const failed = () => warn(
      'Could not save your changes here. Download a copy before leaving.');

    try {
      store = await open('darzs/v1/' + scope);
      const edits = await read(store);
      revision = edits.get('') || 0;
      edits.delete('');
      for (const [path, content] of edits) {
        if (!writable(path)) throw Error('Invalid saved file.');
        const file = local(path);
        if (content === null) {
          if (FS.analyzePath(file).exists) FS.unlink(file);
        } else {
          write(file, content);
        }
      }
      store.onversionchange = store.onclose = unavailable;
      current = snapshot(root, []);
    } catch { unavailable(); }

    const flush = () => {
      if (saving) return;
      try {
        const downloads = [];
        const next = snapshot(root, downloads);
        if (downloads.length) Module['gardenDownload'](downloads);
        if (!store) return;
        const changed = new Map();
        for (const [path, stamp] of next)
          if (current.get(path) !== stamp)
            changed.set(path, FS.readFile(local(path)));
        for (const path of current.keys())
          if (!next.has(path)) changed.set(path, null);
        if (!changed.size) return;

        let stale = false;
        const tx = store.transaction('files', 'readwrite');
        saving = true;
        tx.oncomplete = () => {
          current = next;
          ++revision;
          saving = false;
          Module['gardenSaved']();
          flush();
        };
        tx.onabort = () => {
          saving = false;
          if (!stale) return failed();
          warn('Another tab saved this garden. Download your changes ' +
               'before reloading the latest version.');
        };
        const files = tx.objectStore('files');
        const check = files.get('');
        check.onsuccess = () => {
          if ((check.result || 0) !== revision) {
            stale = true;
            tx.abort();
            return;
          }
          try {
            for (const [key, bytes] of changed) files.put(bytes, key);
            files.put(revision + 1, '');
          } catch { tx.abort(); }
        };
      } catch {
        saving = false;
        failed();
      }
    };

    // There are no concurrent FS writes. Sample between frames and once
    // more at the browser's last opportunity before a mobile page freezes.
    setInterval(flush, 350);
    addEventListener('pagehide', flush);
    document.addEventListener('visibilitychange', flush);
  };
}
