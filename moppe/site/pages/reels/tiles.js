export const duration = 20;
export const beats = [
  [0, 'One tile is late.', 'What fills the gap?'],
  [3, 'The coarse map', 'is already there.'],
  [6, 'But the extra detail', 'stops cold.'],
  [9, 'Watch the four', 'tiles next door.'],
  [12, 'Each fades back', 'to the coarse map.'],
  [16.5, 'The tile arrives.', 'All four fill back in.'],
];

const mint = '#65e2d6';
const paper = '#fff5d8';
const gold = '#ffc457';

export function draw(ctx, t, {render, text, ease, caption}) {
  const blend = ease(10.5, 12.8);
  const image = render([1, +(t < 17.6), blend, 0]);
  ctx.fillStyle = '#09212a';
  ctx.fillRect(0, 0, 540, 960);
  text('Moppe', 32, 52, 28, paper);
  text('TERRAIN  /  STREAMING', 508, 51, 17, mint, 'right');
  caption(32, 120, 46, paper, mint);

  // Slot 27 is late. Close in on its row and the four adjoining edges.
  const tile = 2160 / 16;
  const span = tile * (5 - 2 * ease(1.5, 5));
  const start = 3.5 * tile - span / 2;
  ctx.drawImage(image, start, start, span, span, 36, 210, 468, 468);
  const row = image.getContext('2d').getImageData(0, 472, 2160, 1).data;
  ctx.strokeStyle = gold;
  ctx.lineWidth = 2;
  ctx.beginPath();
  ctx.moveTo(24, 444);
  ctx.lineTo(516, 444);
  ctx.stroke();
  const x = 36 + 468 * ease(5.5, 8.8);
  ctx.beginPath();
  ctx.arc(x, 444, 6, 0, Math.PI * 2);
  ctx.fillStyle = gold;
  ctx.fill();

  text('Fine detail along the line', 36, 735, 24, gold);
  ctx.fillStyle = '#142e45';
  ctx.fillRect(36, 770, 468, 98);
  // Read the shader's green channel: 0.18 at base, 0.77 at full
  // detail. Skip the thin grid ink at tile boundaries.
  ctx.beginPath();
  for (let i = 0; i <= 468; i++) {
    const pixel = Math.floor(start + i * span / 468);
    const local = pixel % tile;
    const sample = pixel - local + Math.max(3, Math.min(tile - 4, local));
    const weight = (row[sample * 4 + 1] - 46) / 150;
    ctx.lineTo(36 + i, 868 - 98 * weight);
  }
  ctx.strokeStyle = mint;
  ctx.lineWidth = 4;
  ctx.stroke();
  ctx.lineTo(504, 868);
  ctx.lineTo(36, 868);
  ctx.fillStyle = '#3dc4b84d';
  ctx.fill();
  ctx.fillStyle = gold;
  ctx.fillRect(x - 1, 760, 2, 118);
  text('Coarse map', 36, 912, 22, paper);
  text(t < 17.6 ? 'Waiting' : 'Ready', 504, 912, 22, mint, 'right');
}
