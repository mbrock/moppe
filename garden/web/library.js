// The same application serves a fresh library and individual gardens.
// Only an individual garden's own page refers to its survey.
{
  const root = '/Gardens';
  const seed = document.documentElement.dataset.garden;
  const home = root + '/Garden';
  Module['arguments'] = seed ? ['--site', home + '/site'] : ['--projects', root];

  const local = path => {
    if (!path || path.includes('\\') || path.includes('\0') ||
        path.split('/').some(s => !s || s.startsWith('.')))
      throw Error('Invalid garden file name');
    return root + '/' + path;
  };
  const write = (path, data) => {
    FS.mkdirTree(path.slice(0, path.lastIndexOf('/')));
    FS.writeFile(path, data, {canOwn: true});
  };
  const fetchFile = async path => {
    const response = await fetch(path, {mode: 'same-origin'});
    if (!response.ok)
      throw Error('Garden download interrupted (' + response.status + ')');
    return response;
  };

  // Undo the packer's optional byte shuffle without rounding even one
  // coordinate. Each channel is a stream of successive differences.
  const unpack = (raw, bytes, width) => {
    const start = raw.length % width;
    const count = (raw.length - start) / width;
    bytes.set(raw.subarray(0, start));
    for (let lane = 0; lane < width; ++lane) {
      const base = start + lane * count;
      let sum = 0;
      for (let i = 0, pos = start + lane; i < count; ++i, pos += width)
        bytes[pos] = sum += raw[base + i];
    }
    if (width === 3)
      for (let i = start; i < bytes.length; i += width) {
        bytes[i] += bytes[i + 1];
        bytes[i + 2] += bytes[i + 1];
      }
  };
  const digest = async data => {
    const hash = await crypto.subtle.digest('SHA-256', data);
    return Array.from(new Uint8Array(hash),
      b => b.toString(16).padStart(2, '0')).join('');
  };
  const loadGarden = async () => {
    const manifest = await (await fetchFile(seed)).json();
    if (manifest.version !== 1)
      throw Error('This garden needs a newer viewer.');
    const pending = manifest.files.slice().sort((a, b) => a.size - b.size);
    const total = pending.reduce((n, file) => n + file.size, 0);
    if (!Number.isSafeInteger(total) || total < 1 || total > 1024 ** 3)
      throw Error('Unexpected survey size.');
    if (typeof DecompressionStream === 'undefined')
      throw Error('Please use a browser with gzip decompression.');
    let done = 0;
    Module['gardenProgress'](0);
    const next = async () => {
      while (pending.length) {
        const {path, size, parts, sha256} = pending.pop();
        const contents = new Uint8Array(size);
        let offset = 0;
        for (const [part, length, width] of parts) {
          if (!/^[a-f0-9]{32}$/.test(part) || ![0, 3, 4, 36].includes(width) ||
              !Number.isSafeInteger(length) || length <= 0 ||
              length > 8388608 || offset + length > size)
            throw Error('Invalid garden part');
          const response = await fetchFile('parts/' + part);
          const stream = response.body.pipeThrough(
            new DecompressionStream('gzip'));
          const reader = stream.getReader();
          const bytes = contents.subarray(offset, offset + length);
          const raw = width ? new Uint8Array(length) : bytes;
          let found = 0;
          while (true) {
            const chunk = await reader.read();
            if (chunk.done) break;
            raw.set(chunk.value, found);
            found += chunk.value.length;
          }
          if (found !== length) throw Error('Incomplete survey data');
          if (width) unpack(raw, bytes, width);
          offset += length;
          done += length;
          Module['gardenProgress'](done / total);
        }
        if (offset !== size || await digest(contents) !== sha256)
          throw Error('Garden file did not match the survey. Please reload.');
        write(local('Garden/' + path), contents);
      }
    };
    await Promise.all(Array.from({length: 4}, next));
  };

  Module['preRun'].push(() => {
    FS.mkdirTree(root);
    addRunDependency('garden');
    (async () => {
      if (seed) {
        if (!navigator.gpu) return;
        await loadGarden();
      }
      const scope = seed ? location.pathname.split('/')[1] : 'library/';
      await Module['openLibrary'](root, scope, local, write);
      removeRunDependency('garden');
    })().catch(error => Module['moppeFail'](error.message));
  });
}
