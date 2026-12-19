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
          else if (output(path))
            downloads.push({name, file, bytes: FS.readFile(file)});
        }
      }
    }
    visit('');
    return state;
  }

  Module['openLibrary'] = async (root, scope, local, write) => {
    const database = 'darzs/v1/' + scope;
    const journal = database + '/pending/';
    const backup = journal + crypto.randomUUID();
    let store, current, saving, revision = 0;
    let pending = new Map();
    const warn = message => {
      store?.close();
      store = null;
      Module['storageWarning'](message);
    };
    const unavailable = () => warn(
      'Browser storage is unavailable. Changes last only in this tab.');
    const failed = () => warn(
      'Could not save your changes here. Download a copy before leaving.');

    // A tab may disappear before its transaction completes. Only replay a
    // backup over its own base or its own in-flight commit, never a peer's.
    let recovered;
    const clear = () => {
      try {
        if (recovered) localStorage.removeItem(recovered);
        recovered = null;
        localStorage.removeItem(backup);
      } catch {} // IndexedDB may still work without localStorage.
    };
    try {
      store = await open(database);
      const edits = await read(store);
      revision = edits.get('') || 0;
      edits.delete('');
      let keys = [];
      try { keys = Object.keys(localStorage); } catch {}
      for (const key of keys) {
        if (!key.startsWith(journal)) continue;
        const record = JSON.parse(localStorage.getItem(key));
        if (!record) continue;
        if (record.base !== revision &&
            !(record.commit === revision && record.queued)) {
          localStorage.removeItem(key);
          continue;
        }
        for (const [path, value] of record.files) {
          const bytes = value === null ? null : Uint8Array.fromBase64(value);
          edits.set(path, bytes);
          pending.set(path, bytes);
        }
        recovered = key;
        break;
      }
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

    const save = () => {
      if (!store || saving || !pending.size) return;
      try {
        const changed = pending;
        pending = new Map();
        // Keep numeric revisions for older clients. Two tabs starting from
        // the same revision must not give their backups the same successor.
        const commit = 1 + Math.floor(Math.random() * Number.MAX_SAFE_INTEGER);
        let stale = false;
        const tx = store.transaction('files', 'readwrite');
        saving = {commit, changed};
        tx.oncomplete = () => {
          revision = commit;
          saving = null;
          if (pending.size) return save();
          clear();
          Module['gardenSaved']();
        };
        tx.onabort = () => {
          saving = null;
          if (!stale) return failed();
          clear();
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
            files.put(commit, '');
          } catch { tx.abort(); }
        };
      } catch {
        failed();
      }
    };

    save();

    // Group the editor's atomic renames (including whole project folders)
    // and removals at the end of the current turn, before the next frame.
    let dirty = false;
    const flush = () => {
      try {
        const downloads = [];
        const next = snapshot(root, downloads);
        if (downloads.length) {
          Module['gardenDownload'](downloads);
          for (const {file} of downloads) FS.unlink(file);
        }
        if (!store) return;
        for (const [path, stamp] of next)
          if (current.get(path) !== stamp)
            pending.set(path, FS.readFile(local(path)));
        for (const path of current.keys())
          if (!next.has(path)) pending.set(path, null);
        current = next;
        save();
      } catch { failed(); }
      finally { dirty = false; }
    };
    const mark = path => {
      if (dirty || !path.startsWith(root + '/') || path.includes('/.')) return;
      dirty = true;
      queueMicrotask(flush);
    };
    FS.trackingDelegate['onMovePath'] = (from, to) => { mark(from); mark(to); };
    FS.trackingDelegate['onDeletePath'] = mark;
    FS.trackingDelegate['onWriteToFile'] = mark;

    // Never start asynchronous work at teardown. Leave a synchronous copy
    // of unacknowledged bytes if the browser has room for one.
    const checkpoint = () => {
      if (!store || !saving) return;
      try {
        const changes = new Map([...saving.changed, ...pending]);
        const files = Array.from(changes, ([path, bytes]) =>
          [path, bytes === null ? null : bytes.toBase64()]);
        localStorage.setItem(backup, JSON.stringify({
          base: revision, commit: saving.commit, queued: pending.size, files,
        }));
      } catch {} // Quota or storage disabled. The original save continues.
    };
    addEventListener('pagehide', checkpoint);
    document.addEventListener('visibilitychange', () => {
      if (document.hidden) checkpoint();
    });
  };
}
