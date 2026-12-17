export const duration = 20;
export const beats = [
  [0, 'Drop a bike', '25 centimetres.'],
  [3, 'The wheel lands', 'first.'],
  [5.5, 'The frame keeps', 'falling.'],
  [8, 'The spring gives', 'the energy back.'],
  [11, 'Same drop.', 'More damping.'],
  [14, 'The damper fights', 'each stroke.'],
  [17, 'Less bounce.', 'A quieter landing.'],
];

const blue = '#153b86', white = '#fff9de', orange = '#ffab51';
const runs = [];

export function draw(ctx, t, {trace, text, caption, ease}) {
  const firm = Number(t >= 11);
  const rows = runs[firm] ??= trace([1, firm ? .72 : .05, 25, 0]);
  const tick = Math.round(120 * (firm ? ease(11.5, 19.4)
    : .21 * ease(.6, 3) + .12 * ease(4.2, 6.9) + .67 * ease(7, 10.2)
      - ease(10.2, 11)));
  const height = (i, j) => 1.25 * rows[4 * (i + 1) + j];
  const frame = 752 - height(tick, 0) * 460;
  const axle = 752 - height(tick, 1) * 460;
  ctx.fillStyle = blue;
  ctx.fillRect(0, 0, 540, 960);
  text('Moppe', 32, 55, 28, white);
  text('SUSPENSION', 508, 54, 17, white, 'right');
  caption(30, 139, t < 3 ? 59 : 50, white, orange);
  ctx.fillStyle = '#ffffff55';
  for (let i = 0; i <= 100; ++i) {
    ctx.fillRect(30, 752 - i * 4.6, i % 5 ? 6 : 18, 1);
  }
  ctx.fillStyle = white;
  ctx.fillRect(0, 752, 540, 4);
  for (let x = 0; x < 550; x += 18) {
    ctx.save();
    ctx.translate(x, 756);
    ctx.rotate(.7);
    ctx.fillRect(0, 0, 2, 16);
    ctx.restore();
  }
  ctx.strokeStyle = white;
  ctx.lineWidth = 17;
  ctx.beginPath();
  ctx.arc(213, axle, .29 * 460 - 8.5, 0, Math.PI * 2);
  ctx.stroke();
  ctx.lineWidth = 2;
  ctx.beginPath();
  ctx.arc(213, axle, 108, 0, Math.PI * 2);
  ctx.stroke();
  ctx.fillStyle = blue;
  ctx.fillRect(157, frame, 112, axle - frame);
  ctx.fillStyle = '#91bbff';
  ctx.fillRect(206, frame, 14, axle - frame);
  ctx.fillRect(199, axle - 70, 28, 70);
  ctx.strokeStyle = orange;
  ctx.lineWidth = 8;
  ctx.lineJoin = 'round';
  ctx.beginPath();
  ctx.moveTo(213, frame);
  for (let i = 1; i < 14; ++i) {
    ctx.lineTo(i % 2 ? 171 : 255, frame + (axle - frame) * i / 14);
  }
  ctx.lineTo(213, axle);
  ctx.stroke();
  ctx.fillStyle = orange;
  ctx.fillRect(94, frame - 16, 238, 32);
  ctx.fillStyle = white;
  ctx.beginPath();
  ctx.arc(213, axle, 18, 0, Math.PI * 2);
  ctx.fill();
  for (const j of [0, 1]) {
    const y = j ? axle : frame, color = j ? white : orange;
    text(j ? 'Axle' : 'Frame', 508, y - 7, 22, color, 'right');
    text(`${Math.round(height(tick, j) * 100)} cm`, 508, y + 32, 33, color, 'right');
  }
  text(firm ? 'More damping' : 'Light damping', 32, 828, 25, white);
  text(`${(tick / 120).toFixed(2)} s`, 508, 828, 25, white, 'right');
  ctx.lineWidth = 4;
  ctx.beginPath();
  for (let i = 0; i <= tick; ++i) {
    ctx.lineTo(32 + 476 * i / 120, 919 - (height(i, 0) - .59) * 175);
  }
  ctx.stroke();
}
