export const duration = 20;
export const beats = [
  [0, 'Three corners.', 'What goes between?'],
  [3, 'Along the base,', 'just green and blue.'],
  [6.5, 'Halfway up,', 'half red.'],
  [10, 'Push the tip', 'into the distance.'],
  [13, 'The stripes shrink', 'near the far tip.'],
  [16.5, 'Same spot on screen.', 'Only a quarter red.'],
];

const white = '#fff4dd';
export function draw(ctx, t, {render, text, ease, caption}) {
  const distance = 1 + 2 * ease(10.7, 14.8);
  const image = render([0, distance, 1, 0], [1, distance, 1, 0]);
  ctx.drawImage(image, 0, 0, 1, 1, 0, 0, 540, 960);
  ctx.drawImage(image, 0, 0, 1080, 1080, 0, 211, 540, 540);
  ctx.save();
  ctx.globalAlpha = ease(8.3, 9.3);
  ctx.drawImage(image, 1080, 0, 1080, 1080, 0, 211, 540, 540);
  ctx.restore();
  text('Moppe', 32, 54, 28, white);
  text('INTERPOLATION', 508, 52, 17, white, 'right');
  caption(32, 139, 42, white);

  const rise = .5 * ease(6.5, 8.2);
  const across = .5 * (ease(2, 5) + ease(3.3, 5.5) - ease(5.5, 6.5));
  const x = 270 + (across - .5) * 475.2;
  const y = 697 - rise * 432;
  ctx.beginPath();
  ctx.arc(x, y, 14, 0, Math.PI * 2);
  ctx.lineWidth = 7;
  ctx.strokeStyle = '#071021';
  ctx.stroke();
  ctx.lineWidth = 4;
  ctx.strokeStyle = white;
  ctx.stroke();

  // Read just inside the base, before the white contours go on.
  const rgb = image.getContext('2d').getImageData(
    Math.max(65, Math.min(1013, Math.round(2 * x) - 1)),
    Math.min(971, 2 * (y - 211)), 2, 1).data;
  const total = rgb[0] + rgb[1] + rgb[2] + rgb[4] + rgb[5] + rgb[6];
  let start = 32;
  for (const [i, colour] of ['#ff5746', '#49ed84', '#5287ff'].entries()) {
    const share = (rgb[i] + rgb[i + 4]) / total;
    ctx.fillStyle = colour;
    ctx.fillRect(start, 768, 476 * share, 42);
    start += 476 * share;
    text(['Red', 'Green', 'Blue'][i], 32 + i * 166, 852, 22, colour);
    text(`${Math.round(200 * share) / 2}%`, 32 + i * 166, 901, 40, white);
  }
}
