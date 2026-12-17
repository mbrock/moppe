export const duration = 19;
export const beats = [
  [0, 'Who painted', 'that silver lining?'],
  [3, 'Just droplets.', 'Evenly packed.'],
  [6, 'Put the sun', 'behind the cloud.'],
  [9, 'Light barely gets', 'through the middle.'],
  [12.5, 'At the rim, it has', 'less cloud to cross.'],
  [16, 'Move the sun.', 'One edge flares.'],
];

export function draw(ctx, t, {render, ease, caption, text}) {
  const night = '#131930', silver = '#edf5ff', gold = '#ffcf72';
  const angle = 14 + 76 * ease(.8, 4) - 90 * ease(5.7, 8.6) + 14 * ease(16, 18.6);
  const image = render([angle, 4, 0, 1]);
  ctx.fillStyle = night;
  ctx.fillRect(0, 0, 540, 960);
  ctx.drawImage(image, 0, 214, 540, 540);
  text('Moppe', 32, 50, 27, silver);
  text('CLOUD LIGHT', 508, 49, 17, silver, 'right');
  caption(30, 124, 44, silver, gold);

  // Trace display brightness across the diameter, ending just inside the sky.
  const row = image.getContext('2d').getImageData(0, 540, 2160, 1).data;
  const scan = ease(6.7, 8.9);
  const cursor = Math.round(270 + 213 * ease(12, 14));
  let dot;
  ctx.strokeStyle = gold;
  ctx.lineWidth = 3;
  ctx.beginPath();
  for (let x = 47; x <= 493; x++) {
    const i = x * 16;
    const luma = .213 * row[i] + .715 * row[i + 1] + .072 * row[i + 2];
    const y = 902 - .53 * luma;
    ctx.lineTo(x, y);
    if (x === cursor) dot = y;
  }
  ctx.stroke();
  ctx.globalAlpha = scan - ease(15, 16);
  ctx.lineWidth = 1.5;
  ctx.setLineDash([4, 5]);
  ctx.beginPath();
  ctx.moveTo(47, 484);
  ctx.lineTo(493, 484);
  ctx.moveTo(cursor, 484);
  ctx.lineTo(cursor, dot);
  ctx.stroke();
  ctx.fillStyle = gold;
  ctx.beginPath();
  ctx.arc(cursor, 484, 7, 0, Math.PI * 2);
  ctx.moveTo(cursor + 7, dot);
  ctx.arc(cursor, dot, 7, 0, Math.PI * 2);
  ctx.fill();
  ctx.globalAlpha = 1;
  text('Brightness across the cloud', 32, 931, 20, silver);
  text(`Sun ${Math.round(angle)}°`, 508, 931, 20, gold, 'right');
}
