export const duration = 19;
export const beats = [
  [0, 'Watch the', 'yellow stripe.'],
  [3, 'The road and rim', 'move together.'],
  [6, 'Squeeze the', 'rear brake.'],
  [9, 'The wheel stops', 'spinning.'],
  [12, 'The bike keeps', 'moving.'],
  [15, 'Now the rubber', 'scrapes along.'],
];

const ink = '#191816', red = '#ef482c', yellow = '#ffe03e', paper = '#fff5d9';
let rows;

export function draw(ctx, t, {trace, text, caption}) {
  rows ??= trace([2, 1, 0, 0]);
  // Slow the film through lock-up. Both distances use the same clock.
  const time = t < 6 ? t / 12 : t < 10 ? .5 + (t - 6) / 20
    : .7 + (t - 10) * 1.3 / 9;
  const tick = time * 120;
  const speed = (i, j) => rows[4 * (1 + i) + j] * 15;
  function travel(j) {
    let distance = 0;
    for (let i = 0; i < tick; i++) {
      distance += speed(i, j) * Math.min(1, tick - i) / 120;
    }
    return distance;
  }
  const road = travel(0) * 500;
  // 29 cm tyre radius, drawn at 500 pixels per metre.
  const spin = travel(1) / .29;
  ctx.fillStyle = red;
  ctx.fillRect(0, 0, 540, 960);
  text('Moppe', 32, 55, 28, ink);
  text('TRAIL 90   /   TYRES', 508, 54, 17, ink, 'right');
  caption(30, 144, t < 3 ? 64 : 53, ink, paper);
  ctx.fillStyle = ink;
  ctx.fillRect(0, 635, 540, 325);
  ctx.save();
  ctx.translate(270, 490);
  ctx.rotate(spin);
  function circle(r, color) {
    ctx.beginPath();
    ctx.arc(0, 0, r, 0, Math.PI * 2);
    ctx.fillStyle = color;
    ctx.fill();
  }
  circle(145, ink);
  circle(104, paper);
  circle(95, red);
  ctx.fillStyle = yellow;
  ctx.fillRect(-9, -145, 18, 40);
  for (let i = 0; i < 24; ++i) {
    ctx.rotate(Math.PI / 12);
    ctx.fillStyle = ink;
    ctx.fillRect(-2, 0, 4, 96);
    ctx.fillStyle = '#ffffff40';
    ctx.fillRect(-1, 133, 3, 10);
  }
  circle(37, paper);
  circle(30, ink);
  ctx.restore();
  ctx.strokeStyle = ink;
  ctx.lineWidth = 26;
  ctx.beginPath();
  ctx.moveTo(270, 490);
  ctx.lineTo(560, 375);
  ctx.stroke();
  ctx.fillStyle = paper;
  ctx.fillRect(261, 481, 18, 18);
  ctx.fillRect(0, 635, 540, 4);
  for (let x = -(road % 140); x < 540; x += 140) ctx.fillRect(x, 659, 68, 8);
  for (const j of [0, 1]) {
    const x = 32 + 250 * j;
    const color = j ? yellow : paper;
    const v = speed(Math.floor(tick), j);
    text(j ? 'Rim' : 'Bike', x, 751, 28, color);
    text(v.toFixed(1), x, 838, 68, color);
    text('m/s', x + 220, 838, 22, color, 'right');
    ctx.fillStyle = '#ffffff30';
    ctx.fillRect(x, 874, 220, 15);
    ctx.fillStyle = color;
    ctx.fillRect(x, 874, 220 * v / 12, 15);
  }
}
