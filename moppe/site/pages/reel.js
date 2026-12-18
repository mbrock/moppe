const topic = document.querySelector('main').dataset.topic;
const screen = document.querySelector('.screen');
const canvas = screen.querySelector('canvas');
const play = document.querySelector('.transport button');
const seek = document.querySelector('.transport input');
const clock = document.querySelector('.transport output');
const recording = new URLSearchParams(location.search).has('record');
let frame;

function stop() {
  cancelAnimationFrame(frame);
  frame = null;
  play.textContent = seek.value === seek.max ? 'Replay' : 'Play';
}

function fallback(error) {
  stop();
  console.warn(error);
  if (recording) {
    window.reelError = String(error);
    return;
  }
  document.querySelector('.transport')?.remove();
  const message = screen.querySelector('p');
  const article = document.createElement('a');
  article.href = `../wiki/${topic}.html`;
  article.textContent = `Read ${canvas.getAttribute('aria-label')} →`;
  message.replaceChildren('This reel needs WebGPU.', article);
  message.hidden = false;
  canvas.remove();
}

// Snapshot the two wiki panels before the browser presents the GPU texture.
// Holds and animated overlays can reuse the last render.
function demo(module, name) {
  const gpu = document.createElement('canvas');
  gpu.id = 'source';
  gpu.hidden = true;
  document.body.append(gpu);
  const image = document.createElement('canvas');
  image.width = gpu.width = 2160;
  image.height = gpu.height = 1080;
  const context = image.getContext('2d');
  const view = module.ccall('wiki_start', 'number',
    ['string', 'string', 'number', 'number'],
    [name, '#source', gpu.width, gpu.height]);
  if (view < 0) throw new Error(`Unknown demo: ${name}`);
  function trace(controls) {
    if (controls.length !== 4) throw new Error('Expected four demo lanes');
    const bytes = new Uint8Array(new Float32Array(controls).buffer);
    const rows = module.ccall('wiki_trace', 'number', ['number', 'array'], [view, bytes]);
    if (rows < 0) throw new Error(`${name} has no simulation`);
    const start = module._wiki_trace_data(view) / Float32Array.BYTES_PER_ELEMENT;
    return module.HEAPF32.slice(start, start + rows * 4);
  }
  let previous;
  function render(...panels) {
    const values = new Float32Array(panels.flat());
    if (values.length !== previous?.length || !values.every((v, i) => v === previous[i])) {
      const ok = module.ccall('wiki_draw', 'number', ['number', 'array', 'number'],
        [view, new Uint8Array(values.buffer), panels.length]);
      if (!ok) throw new Error('WebGPU stopped drawing');
      context.drawImage(gpu, 0, 0);
      previous = values;
    }
    return image;
  }
  return {render, trace};
}

async function start() {
  const adapter = await navigator.gpu?.requestAdapter();
  if (!adapter) throw new Error('No WebGPU adapter');
  const device = await adapter.requestDevice();
  const {default: createWiki} = await import('./wiki.mjs');
  const module = await createWiki({preinitializedWebGPUDevice: device});
  const {duration, beats, draw} = await import(`./reels/${topic}.js`);
  canvas.textContent = beats.map(([, a, b]) => `${a} ${b}`).join(' ');
  const {render, trace} = demo(module, topic);
  await Promise.all(['bold 60px Geomini', '24px Geomini'].map(f => document.fonts.load(f)));
  const ctx = canvas.getContext('2d', {alpha: false});
  ctx.scale(2, 2);
  seek.max = duration;
  function text(value, x, y, size, color, align = 'left') {
    ctx.fillStyle = color;
    ctx.font = `bold ${size}px Geomini`;
    ctx.textAlign = align;
    ctx.fillText(value, x, y);
  }
  function show(time) {
    function ease(start, end) {
      const u = Math.max(0, Math.min(1, (time - start) / (end - start)));
      return u * u * (3 - 2 * u);
    }
    function caption(x, y, size, color, accent = color) {
      const i = beats.findLastIndex(([start]) => time >= start);
      const [start, first, second] = beats[i];
      const end = beats[i + 1]?.[0] ?? duration + 1;
      const enter = i ? ease(start, start + .32) : 1;
      const exit = ease(end - .22, end);
      ctx.save();
      ctx.globalAlpha = enter - exit;
      ctx.translate(0, (1 - enter - exit) * 22);
      text(first, x, y, size, color);
      text(second, x, y + size, size, accent);
      ctx.restore();
    }
    seek.value = time;
    clock.value = `${Math.floor(time)} / ${duration} s`;
    ctx.save();
    draw(ctx, time, {render, trace, text, ease, caption});
    ctx.restore();
  }
  show(0);
  screen.querySelector('p').hidden = true;
  device.lost.then(fallback);
  if (recording) {
    window.reel = {duration, show};
    return;
  }
  play.disabled = seek.disabled = false;
  play.onclick = () => {
    if (frame != null) return stop();
    const from = seek.value === seek.max ? 0 : seek.valueAsNumber;
    const start = performance.now();
    play.textContent = 'Pause';
    function tick() {
      const time = Math.min(duration, from + (performance.now() - start) / 1000);
      try { show(time); } catch (error) { return fallback(error); }
      if (time >= duration) stop();
      else frame = requestAnimationFrame(tick);
    }
    frame = requestAnimationFrame(tick);
  };
  canvas.onclick = () => play.click();
  seek.oninput = () => {
    stop();
    show(seek.valueAsNumber);
  };
  document.onvisibilitychange = () => { if (document.hidden) stop(); };
  if (!matchMedia('(prefers-reduced-motion: reduce)').matches) play.click();
}

start().catch(fallback);
