export const duration = 19;
export const beats = [
  [0, 'These balls', 'can’t collide.'],
  [3.6, 'Same screen.', 'Separate worlds.'],
  [7, 'Put both in', 'one Box3D world.'],
  [10.5, 'Three metres', 'of air vanish.'],
  [13, 'The edges meet.', 'The centres don’t.'],
  [16, 'They stop moving', 'towards each other.'],
];

const paper = '#fff6db', ink = '#2d2044';
const colors = ['#fe562d', '#2988df'];
const runs = [];

export function draw(ctx, t, {trace, caption, ease, text}) {
  const shared = Number(t >= 7);
  const rows = runs[shared] ??= trace([1, shared, 0, 0]);
  const time = ease(0, 6) - ease(6, 7) + .375 * ease(8, 12)
    + .625 * ease(14, 18.8);
  const tick = Math.round(time * 120);
  const x = (i, ball) => 24 + 492 * rows[4 * (1 + i) + ball];
  const y = i => 332 + 4 * i;
  ctx.fillStyle = paper;
  ctx.fillRect(0, 0, 540, 960);
  text('Moppe', 32, 55, 28, ink);
  text('BOX3D', 508, 54, 17, ink, 'right');
  caption(30, 139, t < 3.6 ? 67 : 47, ink, '#bc361d');
  for (let i = 0; i <= 120; i += 15) {
    ctx.fillStyle = '#2d204437';
    ctx.fillRect(24, y(i), 492, 1);
  }
  for (let i = 1; i <= 5; ++i) {
    const axis = 24 + 82 * i;
    text(`${i} m`, axis, 273, 19, ink, 'center');
    ctx.fillStyle = '#2d204421';
    ctx.fillRect(axis, 287, 1, 568);
  }
  // A time strip. Every imprint is 1/8 second after the previous one.
  ctx.save();
  ctx.globalCompositeOperation = 'multiply';
  for (const ball of [0, 1]) {
    ctx.fillStyle = ctx.strokeStyle = colors[ball];
    ctx.lineWidth = 3;
    ctx.beginPath();
    for (let i = 0; i <= tick; ++i) ctx.lineTo(x(i, ball), y(i));
    ctx.stroke();
    for (let i = 0; i < tick; i += 15) {
      ctx.globalAlpha = .24;
      ctx.beginPath();
      ctx.arc(x(i, ball), y(i), 41, 0, 2 * Math.PI);
      ctx.fill();
    }
    ctx.globalAlpha = 1;
    ctx.beginPath();
    ctx.arc(x(tick, ball), y(tick), 41, 0, 2 * Math.PI);
    ctx.fill();
  }
  ctx.restore();
  for (const ball of [0, 1]) {
    ctx.fillStyle = paper;
    ctx.beginPath();
    ctx.arc(x(tick, ball), y(tick), 6, 0, 2 * Math.PI);
    ctx.fill();
  }
  text(shared ? 'One world' : 'Two worlds', 32, 918, 26, ink);
  text(`${Math.round(tick * 1000 / 120)} ms`, 508, 918, 32, ink, 'right');
}
