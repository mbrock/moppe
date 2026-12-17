export const duration = 21;

const ink = '#171526';
const paper = '#faf7ed';
const lime = '#d7fc65';
const lilac = '#c4afff';

export const beats = [
  [0, 'Brighter', 'than white?'],
  [2.5, 'Nine greys.', 'Light doubles →'],
  [5.5, 'Turn up', 'the exposure.'],
  [8.8, 'Four greys hit', 'the same white.'],
  [12, 'Moppe bends', 'the scale instead.'],
  [16, 'Nine shades.', 'And look up…'],
  [18.4, 'There’s the sun.', 'Same exposure.'],
];

export function draw(ctx, t, {render, text, ease, caption}) {
  const ev = -3 * (1 - ease(5.7, 8.7));
  const image = render([ev, 0, 1, 0], [ev, 1, 1, 0]);
  const wipe = ease(12.35, 15.5);
  const accent = wipe < .5 ? lime : lilac;
  ctx.fillStyle = ink;
  ctx.fillRect(0, 0, 540, 960);

  // Carry one vertical cut through both the sky and the meter.
  const edge = 540 * wipe;
  for (const i of [0, 1]) {
    ctx.save();
    ctx.beginPath();
    ctx.rect(i ? 0 : edge, 0, i ? edge : 540 - edge, 386);
    ctx.clip();
    const zoom = 1 + .13 * (1 - ease(0, 5.5)) + .56 * ease(16.4, 20.8);
    ctx.translate(270, 214);
    ctx.scale(zoom, zoom);
    ctx.drawImage(image, i * 1080, 0, 1080, 950, -270, -303, 540, 475);
    ctx.restore();
  }
  if (wipe > 0 && wipe < 1) {
    ctx.fillStyle = lilac;
    ctx.fillRect(edge - 2, 0, 4, 386);
  }
  const shade = ctx.createLinearGradient(0, 0, 0, 135);
  shade.addColorStop(0, '#171526aa');
  shade.addColorStop(1, '#17152600');
  ctx.fillStyle = shade;
  ctx.fillRect(0, 0, 540, 135);
  text('Moppe', 34, 56, 28, paper);
  text('TONE MAPPING', 506, 54, 17, paper, 'right');

  const focus = ease(9.5, 10.4) - ease(11.4, 12) + ease(17, 18) - ease(19, 20);
  ctx.save();
  ctx.translate(270, 214);
  ctx.globalAlpha = focus;
  ctx.fillStyle = ink;
  for (let i = 0; i < 4; ++i) {
    ctx.rotate(Math.PI / 2);
    ctx.fillRect(104 - 70 * focus, -1, 14, 2);
  }
  ctx.restore();

  caption(31, 458, t < beats[1][0] ? 68 : 50, paper, accent);

  // Read the actual nine display codes from each shader's grey wedge.
  const row = image.getContext('2d').getImageData(0, 1010, 2160, 1).data;
  const grey = i => row[4 * (60 + i * 120)];
  text('Screen white', 34, 602, 20, paper);
  ctx.fillStyle = paper;
  ctx.fillRect(34, 616, 472, 1);
  for (let i = 0; i < 9; ++i) {
    const x = 36 + 53 * i;
    const mix = Math.min(1, Math.max(0, (edge - x + 24) / 92));
    const code = Math.round(grey(i) * (1 - mix) + grey(i + 9) * mix);
    const height = code * ease(.05 + .10 * i, .8 + .10 * i);
    const top = 872 - height;
    ctx.fillStyle = `rgb(${code} ${code} ${code})`;
    ctx.fillRect(x, top, 44, height);
    ctx.fillStyle = mix > .5 ? lilac : lime;
    ctx.fillRect(x, top - 4, 44, 4);
    ctx.globalAlpha = ease(8.65 + i * .06, 9 + i * .06);
    text(code, x + 22, top + 26, 18, code > 135 ? ink : paper, 'center');
    ctx.globalAlpha = 1;
  }
  text(wipe < .5 ? 'Hard clip' : 'AgX', 34, 917, 22, accent);
  text(`${ev.toFixed(1)} EV`, 506, 917, 22, paper, 'right');
  for (let i = 0; i <= 24; ++i) {
    ctx.fillStyle = '#817d95';
    ctx.fillRect(169 + i * 9, 911, 1, i % 8 ? 5 : 10);
  }
  ctx.fillStyle = accent;
  ctx.fillRect(167 + (ev + 3) * 72, 898, 5, 23);
}
