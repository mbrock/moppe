export const duration = 20;
export const beats = [
  [0, 'Can a shadow move', 'on a windless day?'],
  [3.5, 'Lower the sun', 'on the right.'],
  [7, 'Sunlight at 45°:', 'one down, one left.'],
  [10.5, 'Raise the meadow.', 'The gap shrinks.'],
  [14, 'Back to sea level.', 'Now add wind.'],
  [17, 'They drift together,', 'still 1.35 km apart.'],
];

export function draw(ctx, t, {render, text, ease, caption}) {
  const sun = 90 - 45 * ease(3.6, 6.9);
  const height = 1350 * (ease(10.5, 13.2) - ease(14, 15.5));
  const wind = -25 + 32 * ease(15.5, 19.9);
  const image = render([sun, height, wind, 0], [sun, height, wind, 1]);
  const paper = '#fff7da', ink = '#142f29';
  ctx.fillStyle = paper;
  ctx.fillRect(0, 0, 540, 960);
  caption(30, 776, 45, ink, '#99511d');
  text('Moppe', 32, 923, 28, ink);
  text('CLOUD SHADOWS', 508, 921, 17, ink, 'right');

  // Both maps have the same scale: 90 points to a kilometre.
  const gap = (1350 - height) / Math.tan(sun * Math.PI / 180);
  const cloud = 270 - 90 * .022 * wind;
  const shadow = cloud - gap * .09;
  for (const i of [0, 1]) {
    const y = i ? 388 : 0;
    ctx.drawImage(image, i * 1080, 224, 1080, 632, 0, y, 540, 316);
    const x = i ? shadow : cloud;
    const cy = y + 158 - 90 * .009 * wind;
    ctx.strokeStyle = ink;
    ctx.lineWidth = 1.7;
    ctx.beginPath();
    ctx.moveTo(x, i ? y : y + 316);
    ctx.lineTo(x, cy);
    ctx.stroke();
    ctx.fillStyle = paper;
    ctx.beginPath();
    ctx.arc(x, cy, 6, 0, 2 * Math.PI);
    ctx.fill();
    ctx.stroke();
    const base = i ? y + 282 : 49;
    ctx.save();
    ctx.shadowColor = '#10292a';
    ctx.shadowBlur = 9;
    text(i ? 'Meadow' : 'Cloud base', 32, base, 24, paper);
    text(i ? `${Math.round(height)} m` : '1,350 m', 508, base, 24, paper, 'right');
    ctx.restore();
  }
  ctx.fillStyle = ink;
  ctx.fillRect(shadow, 351, cloud - shadow, 2);
  for (const x of [shadow, cloud]) ctx.fillRect(x - 1, 342, 2, 20);
  text(`${(gap / 1000).toFixed(2)} km`, 32, 360, 22, ink);
  text(`Sun ${Math.round(sun)}°`, 508, 360, 22, ink, 'right');
}
