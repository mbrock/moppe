const figures = document.querySelectorAll('figure.demo');
const lanes = 'xyzw';

// Animate a slider, not the simulation clock. Seeking to the same value
// always renders the same tick, even if the browser drops frames.
function playback(form, input, seconds, draw) {
  const button = document.createElement('button');
  button.type = 'button';
  button.textContent = 'Play';
  form.append(button);
  let frame;
  function stop() {
    cancelAnimationFrame(frame);
    frame = null;
    button.textContent = 'Play';
  }
  form.addEventListener('reset', stop);
  input.addEventListener('input', stop);
  button.onclick = () => {
    if (frame != null) return stop();
    const span = input.max - input.min;
    const from = input.value === input.max ? 0 : (input.valueAsNumber - input.min) / span;
    const start = performance.now();
    button.textContent = 'Pause';
    function advance(now) {
      const progress = from + Math.max(0, now - start) / (seconds * 1000);
      input.valueAsNumber = Number(input.min) + Math.min(progress, 1) * span;
      draw();
      if (progress >= 1 || !form.isConnected) stop();
      else frame = requestAnimationFrame(advance);
    }
    frame = requestAnimationFrame(advance);
  };
}

function mount(module, figure, index) {
  const {name, controls, compare, title} = JSON.parse(figure.dataset.demo);
  const canvas = document.createElement('canvas');
  canvas.id = `demo-${index}`;
  canvas.setAttribute('aria-label', title);
  canvas.width = 1440;
  canvas.height = 720;
  const form = document.createElement('form');
  const panels = Object.entries(compare ?? {'': {}});
  const values = new Float32Array(panels.length * 4);
  figure.replaceChildren();
  if (compare) {
    const captions = document.createElement('div');
    panels.forEach(([caption, fixed], i) => {
      const label = document.createElement('strong');
      label.textContent = caption;
      captions.append(label);
      for (const [lane, value] of Object.entries(fixed)) {
        values[i * 4 + lanes.indexOf(lane)] = value;
      }
    });
    figure.append(captions);
  }
  figure.append(canvas, form);
  const view = module.ccall('wiki_start', 'number',
    ['string', 'string', 'number', 'number'],
    [name, '#' + canvas.id, canvas.width, canvas.height]);
  if (view < 0) throw new Error(`Unknown demo: ${name}`);
  for (const [lane, spec] of Object.entries(controls)) {
    const label = document.createElement('label');
    const input = document.createElement('input');
    input.name = lane;
    if (typeof spec.value === 'boolean') {
      input.type = 'checkbox';
      input.defaultChecked = spec.value;
      label.append(input, spec.label);
    } else {
      input.type = 'range';
      input.min = spec.min;
      input.max = spec.max;
      input.step = spec.step ?? 1;
      input.defaultValue = spec.value;
      label.append(spec.label, input, document.createElement('output'));
    }
    form.append(label);
    if (spec.play) playback(form, input, spec.play, draw);
  }
  const reset = document.createElement('button');
  reset.type = 'reset';
  reset.textContent = 'Reset';
  form.append(reset);

  let pending = false;
  function draw() {
    pending = false;
    for (const input of form.querySelectorAll('input')) {
      const value = input.type === 'range' ? input.valueAsNumber : Number(input.checked);
      if (input.type === 'range') {
        input.nextElementSibling.value = value + (controls[input.name].unit ?? '');
      }
      const lane = lanes.indexOf(input.name);
      for (let i = lane; i < values.length; i += 4) values[i] = value;
    }
    const ok = module.ccall('wiki_draw', 'number', ['number', 'array', 'number'],
      [view, new Uint8Array(values.buffer), panels.length]);
    if (!ok) figure.textContent = 'WebGPU stopped drawing. Reload to try again.';
  }
  form.oninput = form.onreset = () => {
    if (!pending) requestAnimationFrame(draw);
    pending = true;
  };
  draw();
}

function unavailable(message) {
  for (const figure of figures) figure.textContent = message;
}

try {
  unavailable('Starting WebGPU…');
  const adapter = await navigator.gpu?.requestAdapter();
  if (!adapter) {
    unavailable('This experiment needs WebGPU. Try a browser with hardware acceleration enabled.');
  } else {
    const device = await adapter.requestDevice();
    device.lost.then(() => unavailable('WebGPU disconnected. Reload to try again.'));
    const {default: createWiki} = await import('./wiki.mjs');
    const module = await createWiki({preinitializedWebGPUDevice: device});
    figures.forEach((figure, index) => mount(module, figure, index));
  }
} catch (error) {
  console.error(error);
  unavailable('Could not start the experiment. Check WebGPU support and reload.');
}
