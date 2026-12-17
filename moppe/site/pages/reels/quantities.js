export const duration = 19;
export const beats = [
  [0, 'What makes a wave', 'shrink near shore?'],
  [3, 'Watch the orange', 'line of wave tips.'],
  [6, 'Half the depth here.', 'Half the wave height.'],
  [9.5, 'What if we gave it', 'pixels instead?'],
  [12.5, 'Then resizing a window', 'could change the sea.'],
  [16, 'Luv checks the units', 'before the game runs.'],
];

const ink = '#123949';
const red = '#ae3611';
export function draw(ctx, t, {render, text, ease, caption}) {
  const depth = 4 - 2 * (ease(3.5, 6.5) - ease(7.8, 9.5));
  const image = render([depth, 1, 0, 0]);
  ctx.drawImage(image, 0, 0, 1, 1, 0, 0, 540, 960);
  text('Moppe', 32, 54, 28, ink);
  text('TYPED QUANTITIES', 508, 52, 17, ink, 'right');
  caption(32, 136, 38, ink);
  ctx.drawImage(image, 0, 0, 2160, 1080, 0, 202, 540, 480);
  // Sounding rod from still water to the sloping bed at the right edge.
  const surface = 202 + 480 * .38;
  ctx.fillStyle = ink;
  ctx.fillRect(0, surface, 540, 1);
  for (let i = 0; i < depth * 4; ++i) {
    ctx.fillStyle = i % 2 ? ink : '#fff9e5';
    ctx.fillRect(516, surface + 12 * i, 12, Math.min(12, depth * 48 - i * 12));
  }
  ctx.fillStyle = '#fff5e1';
  ctx.fillRect(0, 660, 540, 300);
  text('Depth at right', 32, 736, 28, ink);
  text(`${depth.toFixed(1)} m`, 508, 736, 34, ink, 'right');
  ctx.fillStyle = ink;
  ctx.fillRect(32, 757, depth * 119, 12);
  ctx.globalAlpha = ease(9.6, 10.5);
  const width = 1080 - Math.round(720 * (ease(12, 14) - ease(14, 16)));
  text('Window width', 32, 845, 28, red);
  text(`${width} px`, 508, 845, 34, red, 'right');
  ctx.fillStyle = red;
  ctx.fillRect(32, 866, width * 476 / 1080, 12);
  ctx.fillRect(30, 835, 480 * ease(15.9, 16.6), 4);
}
