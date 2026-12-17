export const duration = 19;
export const beats = [
  [0, 'Can you stand', 'on a 100% hill?'],
  [3, 'One metre up.', 'One across.'],
  [6, 'Plant a pencil', 'square to the hill.'],
  [9, 'Above the line?', 'You can stand.'],
  [12, 'One more point…', 'Too steep.'],
  [15.5, 'Same test on', 'the way down.'],
];

const sky = '#0f2633', cream = '#f6f2d9', gold = '#fac561';

export function draw(ctx, t, {trace, text, caption, ease}) {
  const grade = Math.round(100 * ease(.3, 3) + 20 * ease(8.9, 10.6)
    + ease(12.4, 12.8) + 49 * ease(13.5, 15) - 340 * ease(15.6, 18.4));
  const [nx, ny, stands, limit] = trace([grade, 0, 0, 0]);
  const angle = Math.atan2(nx, ny);
  const ink = stands ? '#5ef5ca' : '#ff7052';
  ctx.fillStyle = sky;
  ctx.fillRect(0, 0, 540, 960);
  ctx.save();
  ctx.translate(270, 605);
  ctx.beginPath();
  ctx.arc(0, 0, 255, 0, 2 * Math.PI);
  ctx.strokeStyle = cream;
  ctx.stroke();
  ctx.clip();
  ctx.save();
  ctx.rotate(angle);
  ctx.fillStyle = '#246064';
  ctx.fillRect(-260, 0, 520, 260);
  ctx.fillStyle = '#19474c';
  for (let i = 20; i < 260; i += 14) ctx.fillRect(-260, i, 520, i / 32);
  ctx.fillStyle = cream;
  ctx.fillRect(-260, -3, 520, 6);
  ctx.restore();
  for (let i = -60; i <= 60; i += 2) {
    ctx.save();
    ctx.rotate(i * Math.PI / 180);
    ctx.fillStyle = '#ffffff80';
    ctx.fillRect(-1, -255, 2, i % 10 ? 6 : 15);
    ctx.restore();
  }
  const pencil = ease(5.8, 7);
  ctx.save();
  ctx.globalAlpha = ease(2.9, 3.4) * (1 - pencil);
  ctx.strokeStyle = cream;
  ctx.setLineDash([5, 4]);
  ctx.beginPath();
  ctx.moveTo(0, 0);
  ctx.lineTo(145, 0);
  ctx.lineTo(145, -145);
  ctx.stroke();
  text('1 m', 74, 31, 24, cream, 'center');
  text('1 m', 158, -61, 24, cream);
  ctx.restore();
  ctx.globalAlpha = ease(7.3, 8.5);
  ctx.fillStyle = gold;
  ctx.fillRect(-255, -220 * limit - 2, 510, 4);
  ctx.globalAlpha = 1;
  ctx.rotate(angle);
  ctx.fillStyle = ink;
  ctx.fillRect(-10, -200 * pencil, 20, 200 * pencil);
  ctx.beginPath();
  ctx.moveTo(-10, -200 * pencil);
  ctx.lineTo(0, -220 * pencil);
  ctx.lineTo(10, -200 * pencil);
  ctx.fill();
  ctx.fillStyle = '#0003';
  ctx.fillRect(3, -200 * pencil, 7, 200 * pencil);
  ctx.fillStyle = cream;
  ctx.beginPath();
  ctx.arc(0, 0, 14, 0, Math.PI * 2);
  ctx.fill();
  ctx.restore();

  text('Moppe', 32, 55, 28, cream);
  text('GROUND CONTACT', 508, 54, 17, gold, 'right');
  caption(30, 143, t < 3 ? 65 : 51, cream, ink);
  text(`${grade}%`, 32, 302, 44, cream);
  text(`${Math.round(Math.abs(angle) * 180 / Math.PI)}°`,
    508, 302, 44, cream, 'right');
  text(stands ? 'Walkable' : 'Too steep', 270, 921, 31, ink, 'center');
}
