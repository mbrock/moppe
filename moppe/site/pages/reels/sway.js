export const duration = 21;
export const beats = [
  [0, 'Is this spruce', 'moving?'],
  [3, 'Magnify the sway', '24 times.'],
  [6, 'Freeze the gust.', 'Follow the tip.'],
  [9, 'Halfway up, how', 'far did it move?'],
  [12, 'Just a quarter', 'as far.'],
  [15, 'The roots stay put.', 'The trunk curves.'],
  [18, 'Now add a flutter', 'to the branches.'],
];

const ink = '#113541';
const paper = '#fff9d9';
const line = '#ac341f';

export function draw(ctx, t, {render, text, ease, caption}) {
  const time = .5 * (Math.min(t, 7.6) + Math.max(0, t - 16));
  const scale = 1 + 23 * ease(3, 5);
  const image = render([time, 30, scale, 0], [time, 30, scale, ease(18, 18.6)]);
  ctx.fillStyle = '#b0d4db';
  ctx.fillRect(0, 0, 540, 960);
  ctx.fillStyle = '#47593d';
  ctx.fillRect(0, 800, 540, 160);
  ctx.drawImage(image, t < 18 ? 0 : 1080, 0, 1080, 1080, -80, 200, 700, 700);
  text('Moppe', 32, 54, 28, ink);
  text('WIND', 508, 52, 17, ink, 'right');
  caption(32, 130, 48, ink);
  text('12 m spruce', 32, 902, 25, paper);
  text(`Sway ×${Math.round(scale)}`, 508, 902, 25, paper, 'right');

  if (t < 7.6 || t >= 16) return;
  // Locate the tip in the bend-only panel, ignoring the orange plumb line.
  const scan = image.getContext('2d').getImageData(0, 87, 1080, 1).data;
  let first = 0;
  while (first < 1080 && scan[first * 4] > 150) first++;
  const dx = (first / 1080 + .016 - .5) * 700;
  const top = 256, height = 581;
  ctx.globalAlpha = ease(7.6, 8) - ease(15.6, 16);
  ctx.strokeStyle = paper;
  ctx.lineWidth = 4;
  ctx.beginPath();
  ctx.moveTo(270, top + height);
  ctx.quadraticCurveTo(270, top + height / 2, 270 + dx, top);
  ctx.stroke();

  // Four equal strides at the tip become a single stride at half height.
  const drop = ease(10.5, 12.2);
  for (const [fraction, count, start] of [[0, 4, 7.6], [drop / 2, 1, 10], [1, 0, 14.8]]) {
    const y = top + fraction * height;
    ctx.save();
    ctx.globalAlpha *= ease(start, start + .5);
    ctx.fillStyle = line;
    ctx.fillRect(270, y - 5, count * dx / 4, 10);
    for (let i = 0; i <= count; i++) {
      ctx.fillStyle = paper;
      ctx.strokeStyle = line;
      ctx.lineWidth = 3;
      ctx.beginPath();
      ctx.arc(270 + i * dx / 4, y, 6, 0, Math.PI * 2);
      ctx.fill();
      ctx.stroke();
    }
    ctx.restore();
  }
}
