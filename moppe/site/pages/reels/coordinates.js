export const duration = 18;
export const beats = [
  [0, 'How does a shader', 'pick a colour?'],
  [3, 'Move right.', 'More red.'],
  [6, 'Now move down.', 'More green.'],
  [9, 'Two numbers.', 'One address.'],
  [12, 'This map shows', 'addresses as colour.'],
  [15, 'Red across.', 'Green down.'],
];

const paper = '#fff6dc';
const ink = '#211d29';

export function draw(ctx, t, {render, text, ease, caption}) {
  const u = .18 + .64 * (ease(3, 5.5) - ease(9.4, 12) + ease(15, 16.3));
  const v = .18 + .64 * (ease(6, 8.5) - ease(12, 14.5) + ease(16.3, 17.7));
  // Keep a clean copy beside the crosshair for the colour chip.
  const image = render([u, v, 0, 0], [-1, -1, 0, 0]);
  ctx.fillStyle = paper;
  ctx.fillRect(0, 0, 540, 960);
  text('Moppe', 32, 54, 28, ink);
  text('FRAGMENT COORDINATES', 508, 52, 17, ink, 'right');
  caption(32, 136, 43, ink);
  ctx.drawImage(image, 0, 0, 1080, 1080, 32, 228, 476, 476);
  ctx.save();
  ctx.translate(32 + u * 476, 228 + v * 476);
  ctx.beginPath();
  ctx.arc(0, 0, 42, 0, Math.PI * 2);
  ctx.lineWidth = 11;
  ctx.strokeStyle = ink;
  ctx.stroke();
  ctx.lineWidth = 7;
  ctx.strokeStyle = paper;
  ctx.stroke();
  ctx.clip();
  ctx.drawImage(image, 1080 + u * 1080, v * 1080, 1, 1, -43, -43, 86, 86);
  ctx.restore();

  for (const [y, label, value, colour] of [
    [780, 'U', u, '#e93525'], [860, 'V', v, '#00984e'],
  ]) {
    text(label, 32, y + 12, 34, ink);
    text(value.toFixed(2), 508, y + 12, 34, ink, 'right');
    ctx.fillStyle = '#eadfc4';
    ctx.fillRect(86, y - 16, 316, 32);
    ctx.fillStyle = colour;
    ctx.fillRect(86, y - 16, 316 * value, 32);
    ctx.fillStyle = ink;
    ctx.fillRect(84 + 316 * value, y - 22, 4, 44);
  }
}
