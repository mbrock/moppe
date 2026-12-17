export const duration = 19;
export const beats = [
  [0, 'Is it worth', 'tucking in?'],
  [3, 'Same hill.', 'Neck and neck.'],
  [6, 'Then the skier', 'in red pulls ahead.'],
  [9, 'Double the speed,', 'four times the drag.'],
  [12.5, 'A full tuck saves', 'about half the drag.'],
  [16, 'Now look', 'at the lead.'],
];

const snow = '#fffdf1', sky = '#88cad3', ink = '#172c44';
const coats = ['#225396', '#c03624'];
let rows;

export function draw(ctx, t, {trace, text, caption, ease}) {
  rows ??= trace([8, 50, 0, 0]);
  const tick = Math.round(960 * Math.min(1, t / 17.5));
  const speed = (i, j) => 25 * rows[4 * (i + 1) + j];
  let distance = 0, lead = 0;
  for (let i = 1; i <= tick; ++i) {
    distance += speed(i, 0) / 120;
    lead += (speed(i, 1) - speed(i, 0)) / 120;
  }
  ctx.fillStyle = sky;
  ctx.fillRect(0, 0, 540, 960);
  ctx.fillStyle = '#ffe487';
  ctx.beginPath();
  ctx.arc(467 - distance, 320, 72, 0, Math.PI * 2);
  ctx.fill();
  text('Moppe', 32, 55, 28, ink);
  text('DOWNHILL   /   50%', 508, 54, 17, ink, 'right');
  caption(30, 142, t < 3 ? 66 : 46, ink, coats[1]);
  for (let i = 0; i < 3; i++) {
    ctx.fillStyle = ['#bde1e3', '#558caa', '#345b78'][i];
    ctx.beginPath();
    ctx.moveTo(0, 680);
    for (let k = -1; k < 14; k++) {
      ctx.lineTo(k * 98 - distance * (1 + i), 325 + 65 * i + 60 * Math.sin(k * 4 + i));
    }
    ctx.lineTo(540, 680);
    ctx.fill();
  }
  for (const j of [0, 1]) {
    ctx.save();
    ctx.translate(0, 401 + j * 195);
    ctx.transform(1, .5, 0, 1, 0, 0);
    ctx.fillStyle = j ? snow : '#d4ebef';
    ctx.fillRect(0, 0, 540, 330);
    ctx.fillStyle = '#99c3d0';
    for (let k = -(distance * 19 % 95); k < 540; k += 95) {
      ctx.fillRect(k, 14, 42, 3);
      ctx.fillRect(k + 36, 24, 18, 2);
    }
    ctx.translate(124 + j * lead * 19, 0);
    ctx.transform(1, -.5, 0, 1, 0, 0);
    ctx.rotate(Math.atan(.5));
    const tuck = j * ease(2.8, 5.6);
    ctx.lineCap = ctx.lineJoin = 'round';
    ctx.strokeStyle = ink;
    ctx.lineWidth = 7;
    ctx.beginPath();
    ctx.moveTo(-76, -3);
    ctx.lineTo(66, -3);
    ctx.quadraticCurveTo(80, -3, 84, -15);
    ctx.stroke();
    ctx.lineWidth = 16;
    ctx.beginPath();
    ctx.moveTo(0, -12);
    ctx.lineTo(9 + tuck * 13, -38);
    ctx.lineTo(-18, -67 + 26 * tuck);
    ctx.stroke();
    ctx.translate(-18, -67 + 26 * tuck);
    ctx.rotate(.32 + .96 * tuck);
    ctx.fillStyle = coats[j];
    ctx.beginPath();
    ctx.roundRect(-15, -51, 30, 60, 12);
    ctx.fill();
    ctx.fillStyle = ink;
    ctx.beginPath();
    ctx.arc(0, -64, 16, 0, Math.PI * 2);
    ctx.fill();
    ctx.fillStyle = '#ffe487';
    ctx.fillRect(3, -68, 15, 8);
    ctx.strokeStyle = snow;
    ctx.lineWidth = 8;
    ctx.beginPath();
    ctx.moveTo(0, -36);
    ctx.lineTo(-7, -10);
    ctx.lineTo(18, 2 - 23 * tuck);
    ctx.stroke();
    ctx.restore();
  }
  ctx.fillStyle = snow;
  ctx.fillRect(0, 815, 540, 145);
  for (const j of [0, 1]) {
    const x = 32 + 252 * j;
    text(j ? 'Tuck' : 'Upright', x, 853, 25, coats[j]);
    text(`${speed(tick, j).toFixed(1)} m/s`, x, 916, 44, coats[j]);
  }
}
