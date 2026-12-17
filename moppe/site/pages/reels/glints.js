export const duration = 20;
export const beats = [
  [0, 'Same red.', 'Different shine.'],
  [3, 'The paint flashes', 'almost white.'],
  [5, 'That light missed', 'the red pigment.'],
  [7.5, 'Metal tints the', 'reflection itself.'],
  [10, 'Roughen both.', 'The glints spread.'],
  [13, 'Brush a clear coat', 'over both.'],
  [16, 'A sharp white glint', 'on top of each.'],
];

export function draw(ctx, t, {render, ease, caption, text}) {
  const rough = .32 + .36 * ease(10.2, 12.8);
  const angle = -55 + 85 * ease(0, 4) - 55 * ease(6, 12) + 75 * ease(16, 20);
  const coat = ease(14, 15.4);
  const image = render([rough, angle, coat, 0], [rough, angle, coat, 1]);
  const paper = '#ffeed7', ink = '#3a1820', red = '#ae361e';
  ctx.fillStyle = paper;
  ctx.fillRect(0, 0, 540, 960);
  text('Moppe', 32, 52, 28, ink);
  text('FINISHES', 508, 50, 17, red, 'right');
  caption(30, 131, 48, ink, red);

  // Follow the normal halfway between the demo's sun and the viewer.
  const a = angle * Math.PI / 180;
  const length = Math.sqrt(2 + 1.6 * Math.cos(a));
  const dx = .8 * Math.sin(a) / length, dy = -.6 / length;
  for (const i of [0, 1]) {
    const y = 378 + i * 348;
    const source = 540 + i * 1080;
    ctx.save();
    ctx.beginPath();
    ctx.arc(180, y, 149.5, 0, Math.PI * 2);
    ctx.clip();
    ctx.drawImage(image, source - 540, 0, 1080, 1080, 0, y - 180, 360, 360);
    ctx.restore();

    const x = 180 + 150 * dx, cy = y + 150 * dy;
    ctx.strokeStyle = ink;
    ctx.lineWidth = 1.5;
    ctx.beginPath();
    ctx.moveTo(x + 26, cy);
    ctx.lineTo(354, cy);
    ctx.stroke();
    ctx.strokeStyle = paper;
    ctx.beginPath();
    ctx.arc(x, cy, 26, 0, Math.PI * 2);
    ctx.stroke();
    ctx.save();
    ctx.beginPath();
    ctx.arc(432, cy, 78, 0, Math.PI * 2);
    ctx.clip();
    ctx.drawImage(image, source + 450 * dx - 78, 540 + 450 * dy - 78,
                  156, 156, 354, cy - 78, 156, 156);
    ctx.restore();
    text(i ? 'Metal' : 'Paint', 432, cy + 121, 32, ink, 'center');
    const focus = i ? ease(7.5, 8) - ease(9.6, 10) : ease(3, 3.5) - ease(7, 7.5);
    ctx.fillStyle = red;
    ctx.fillRect(432 - 40 * focus, cy + 132, 80 * focus, 4);
  }
  text(`Roughness  ${rough.toFixed(2)}`, 32, 925, 22, ink);
  text(coat ? 'Clear coat' : 'Bare surface', 508, 925, 22, red, 'right');
}
