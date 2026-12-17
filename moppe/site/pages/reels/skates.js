export const duration = 18;
export const beats = [
  [0, 'One second', 'to turn 90°.'],
  [3, 'Both skaters', 'steer hard right.'],
  [6, 'Starting twice', 'as fast…'],
  [9, '…gets you half', 'the turn.'],
  [12, 'The edge can only', 'push so hard.'],
  [15, 'Only the slower', 'skater makes it.'],
];

const ice = '#def6fb', ink = '#10324e';
const colors = ['#c62853', '#1759b6'];
let rows;

export function draw(ctx, t, {trace, caption, text, ease}) {
  rows ??= trace([1, 1, 0, 0]);
  const tick = Math.round(120 * (.72 * ease(.3, 9) + .28 * ease(11, 16)));
  const angle = j => Math.PI * rows[4 * (1 + tick) + j];
  ctx.fillStyle = ice;
  ctx.fillRect(0, 0, 540, 960);
  ctx.strokeStyle = '#ffffffac';
  ctx.lineWidth = 2;
  for (let i = 0; i < 25; i++) {
    ctx.beginPath();
    ctx.arc(570 * Math.sin(i), 1040 * Math.cos(4 * i), 380 + i, 0, Math.PI * 2);
    ctx.stroke();
  }
  text('Moppe', 32, 55, 28, ink);
  text('ICE SKATING', 508, 54, 17, ink, 'right');
  caption(30, 138, t < 3 ? 66 : 51, ink, colors[0]);
  ctx.save();
  ctx.translate(93, 631);
  for (let i = 0; i <= 110; i += 2) {
    ctx.save();
    ctx.rotate(i * Math.PI / 180);
    ctx.fillStyle = i === 90 ? ink : '#58869a';
    ctx.fillRect(-1, -366, 2, i % 10 ? 7 : 17);
    if (i === 90 || i === 0) ctx.fillRect(-1, -350, 2, 350);
    ctx.restore();
  }
  text('90°', 374, 8, 25, ink);
  text('0°', -12, -345, 25, ink, 'right');
  for (const j of [0, 1]) {
    ctx.save();
    const r = j ? 213 : 325;
    ctx.strokeStyle = colors[j];
    ctx.lineWidth = 13;
    ctx.beginPath();
    ctx.arc(0, 0, r, -Math.PI / 2, angle(j) - Math.PI / 2);
    ctx.stroke();
    ctx.rotate(angle(j));
    ctx.fillStyle = colors[j];
    ctx.fillRect(-3, -r, 6, r);
    ctx.translate(0, -r);
    ctx.beginPath();
    ctx.moveTo(0, -20);
    ctx.lineTo(19, 23);
    ctx.lineTo(0, 15);
    ctx.lineTo(-19, 23);
    ctx.closePath();
    ctx.strokeStyle = ice;
    ctx.lineWidth = 7;
    ctx.stroke();
    ctx.fill();
    ctx.restore();
  }
  ctx.fillStyle = ink;
  ctx.beginPath();
  ctx.arc(0, 0, 13, 0, Math.PI * 2);
  ctx.fill();
  ctx.restore();
  for (const j of [0, 1]) {
    const x = 32 + 263 * j;
    text(j ? 'Start at 10 m/s' : 'Start at 5 m/s', x, 788, 24, colors[j]);
    text(`${Math.round(angle(j) * 180 / Math.PI)}°`, x, 870, 78, colors[j]);
  }
  ctx.fillStyle = ink;
  ctx.fillRect(32, 917, 365 * tick / 120, 6);
  text(`${(tick / 120).toFixed(2)} s`, 508, 927, 23, ink, 'right');
}
