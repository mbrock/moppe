export const duration = 21;
export const beats = [
  [0, 'How high can', 'this lake rise?'],
  [3, 'Raise the ridge', 'on the left.'],
  [6, 'The lake rises', 'with it…'],
  [9, 'Then it stops', 'at five metres.'],
  [12, 'Water can now', 'escape to the right.'],
  [15, 'Dig deeper.', 'Same waterline.'],
  [18, 'The lowest pass', 'sets the level.'],
];

const ink = '#183743';
const sun = '#ff572c';
const cream = '#fff4d4';

export function draw(ctx, t, {render, trace, text, ease, caption}) {
  const left = 3 + 2 * ease(3.4, 7.7) + 3 * ease(7.7, 10.8);
  const floor = -4 * ease(15.3, 17.4);
  const controls = [left, floor, 0, 0];
  const image = render(controls);
  const unit = 540 / 14;
  const sea = 205 + 9 * unit;
  const height = m => sea - unit * m;
  ctx.fillStyle = '#3b302e';
  ctx.fillRect(0, 0, 540, 960);
  const sky = ctx.createLinearGradient(0, 0, 0, 205);
  sky.addColorStop(0, '#65aecf');
  sky.addColorStop(1, '#8fc2d6');
  ctx.fillStyle = sky;
  ctx.fillRect(0, 0, 540, 205);
  ctx.drawImage(image, 0, 205, 540, 540);
  text('Moppe', 32, 54, 28, ink);
  text('LAKES', 508, 52, 17, ink, 'right');

  // The flood simulation puts the water level in lane y at the basin centre.
  const level = trace(controls)[7 * 4 + 1];
  const surface = height(level);
  ctx.fillStyle = sun;
  ctx.beginPath();
  ctx.arc(270, 155, 62, 0, Math.PI * 2);
  ctx.fill();
  text(`${level.toFixed(1)} m`, 270, 166, 34, cream, 'center');
  ctx.strokeStyle = sun;
  ctx.lineWidth = 2;
  ctx.beginPath();
  ctx.moveTo(270, 215);
  ctx.lineTo(270, surface);
  ctx.stroke();
  ctx.fillStyle = cream;
  ctx.fillRect(183, surface - 2, 174, 4);
  text('Sea level', 96, sea + 29, 19, cream);

  for (const [x, ridge, dir] of [[3 * unit, left, -1], [11 * unit, 5, 1]]) {
    const y = height(ridge);
    text(`${ridge.toFixed(1)} m`, x, y - 24, 25, ink, 'center');
    ctx.fillStyle = ink;
    ctx.beginPath();
    ctx.arc(x, y, 5, 0, Math.PI * 2);
    ctx.fill();
    const spill = dir < 0 ? 1 - ease(6.8, 7.7) : ease(10.7, 12);
    ctx.save();
    ctx.globalAlpha = spill;
    ctx.strokeStyle = sun;
    ctx.lineWidth = 4;
    ctx.lineCap = 'round';
    ctx.setLineDash([7, 11]);
    ctx.lineDashOffset = -30 * t;
    ctx.beginPath();
    ctx.moveTo(x + dir * 10, y);
    ctx.quadraticCurveTo(x + dir * 56, y, x + dir * 75, y + 83);
    ctx.stroke();
    ctx.restore();
  }
  caption(32, 825, 50, cream, '#ffb68b');
}
