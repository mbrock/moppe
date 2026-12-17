export const duration = 19;
export const beats = [
  [0, 'Walk straight', 'at a tree.'],
  [3, 'The trunk blocks', 'your whole step.'],
  [5.8, 'Start 30 cm', 'to the right.'],
  [9, 'Still walking', 'straight ahead…'],
  [12, 'Lose the push', 'into the trunk.'],
  [15, 'Keep the part', 'along the bark.'],
];

const moss = '#193d30', leaf = '#d4f585', cream = '#fff2cd';

export function draw(ctx, t, {trace, text, caption, ease}) {
  const offset = .3 * ease(6, 7);
  const time = ease(.4, 3) - ease(5, 5.8) + .72 * ease(7, 10)
    + .23 * ease(13, 16) + 1.05 * ease(16, 19);
  const [forward, side, , radius, trunk] = trace([time, offset, 0, 0]);
  const zoom = ease(9, 11) - ease(15.8, 18);
  const contact = ease(10, 11) - ease(15.5, 16);
  const s = 110 + zoom * 115;
  ctx.fillStyle = moss;
  ctx.fillRect(0, 0, 540, 960);
  ctx.save();
  ctx.beginPath();
  ctx.rect(0, 245, 540, 624);
  ctx.clip();
  ctx.translate(270 - 50 * zoom, 545 - 30 * zoom);
  ctx.scale(s, s);
  function disc(x, y, r, color) {
    ctx.fillStyle = color;
    ctx.beginPath();
    ctx.arc(x, y, r, 0, Math.PI * 2);
    ctx.fill();
  }
  for (let i = 1; i <= 240; i++) {
    const x = 2.7 * Math.sin(i * 7.31), y = 3.1 * Math.sin(i * 4.13);
    if (Math.abs(x) < 1) continue;
    ctx.save();
    ctx.translate(x, y);
    ctx.rotate(i);
    ctx.fillStyle = i % 3 ? '#305a3c' : '#527346';
    for (let j = 0; j < 3; ++j) {
      ctx.rotate(.55);
      ctx.fillRect(0, 0, .018, .11);
    }
    ctx.restore();
  }
  ctx.strokeStyle = '#ffedbb66';
  ctx.lineWidth = .012;
  ctx.beginPath();
  ctx.arc(0, 0, radius + trunk, 0, Math.PI * 2);
  ctx.stroke();
  ctx.setLineDash([.06, .06]);
  ctx.beginPath();
  ctx.moveTo(offset, 2.25);
  ctx.lineTo(offset, -3);
  ctx.stroke();
  disc(0, 0, trunk, '#692f17');
  for (let i = 10; i > 0; --i) {
    disc(.022 * Math.sin(i / 3), .007 * i, i * .032,
      i % 2 ? '#dc8343' : '#ffbc69');
  }
  // Decompose the intended step in the contact plane, viewed from above.
  const a = Math.atan2(side, -forward);
  ctx.save();
  ctx.translate(side, -forward);
  ctx.rotate(-a);
  ctx.globalAlpha = contact;
  ctx.fillStyle = cream;
  ctx.fillRect(-.88, -radius, 1.76, .012);
  ctx.restore();
  disc(side, -forward, radius, leaf);
  disc(side, -forward, .07, moss);
  ctx.translate(side, -forward);
  function arrow(x, y, color) {
    ctx.save();
    ctx.rotate(Math.atan2(y, x));
    const length = Math.hypot(x, y);
    ctx.fillStyle = color;
    ctx.fillRect(0, -.018, length - .07, .036);
    ctx.beginPath();
    ctx.moveTo(length, 0);
    ctx.lineTo(length - .1, .07);
    ctx.lineTo(length - .1, -.07);
    ctx.fill();
    ctx.restore();
  }
  ctx.globalAlpha = 1 - contact;
  arrow(0, -.58, cream);
  ctx.rotate(-a);
  ctx.globalAlpha = contact * (1 - ease(12.5, 14));
  arrow(0, -.8 * Math.cos(a), '#f55b36');
  ctx.globalAlpha = contact;
  arrow(.8 * Math.sin(a), 0, '#62c4a0');
  ctx.restore();
  text('Moppe', 32, 55, 28, cream);
  text('WALKING', 508, 54, 17, leaf, 'right');
  caption(30, 139, t < 3 ? 66 : 53, cream, leaf);
  text('Start offset', 32, 920, 24, cream);
  text(`${Math.round(offset * 100)} cm`, 508, 920, 32, leaf, 'right');
}
