export const duration = 20;
export const beats = [
  [0, 'How does foam', 'turn into lace?'],
  [3, 'Start with a map', 'of light and dark.'],
  [6, 'Pick the shade', 'halfway between.'],
  [9, 'Put bubbles', 'along that line.'],
  [12, 'More foam fills', 'the pale islands.'],
  [16, 'With less foam,', 'only lace remains.'],
];

const deep = '#032528';
const ivory = '#fffff0';
const lemon = '#eaff73';

export function draw(ctx, t, {render, ease, text, caption}) {
  const flood = ease(12.4, 15.2) - ease(16.3, 19.5);
  const amount = .22 + .47 * flood;
  const image = render([amount, 0, 0, 0], [amount, 0, 0, 1]);
  ctx.fillStyle = deep;
  ctx.fillRect(0, 0, 540, 960);
  text('Moppe', 32, 54, 28, ivory);
  text('FOAM', 508, 52, 17, lemon, 'right');
  caption(32, 137, 51, ivory, lemon);

  // Open a circular window onto the pattern, then shrink it back onto
  // the very same patch of foam. Keep both crops registered as we zoom.
  const radius = 390 * (ease(2.3, 4.4) - ease(8.5, 11.5));
  const side = 520 + 425 * ease(0, 5) - 425 * ease(15, 20);
  const start = (1080 - side) / 2;
  ctx.drawImage(image, 1080 + start, start, side, side, 0, 234, 540, 540);
  ctx.save();
  ctx.beginPath();
  ctx.rect(0, 234, 540, 540);
  ctx.clip();
  ctx.beginPath();
  ctx.arc(270, 504, radius, 0, Math.PI * 2);
  ctx.strokeStyle = lemon;
  ctx.lineWidth = 6;
  ctx.stroke();
  ctx.clip();
  ctx.drawImage(image, start, start, side, side, 0, 234, 540, 540);
  // Light up the contour before peeling the map away.
  const glow = ease(6.5, 8.5);
  ctx.globalAlpha = .65 * glow;
  ctx.fillStyle = deep;
  ctx.fillRect(0, 234, 540, 540);
  ctx.globalAlpha = glow;
  ctx.globalCompositeOperation = 'lighter';
  ctx.drawImage(image, 1080 + start, start, side, side, 0, 234, 540, 540);
  ctx.restore();

  // Pair each shade on one scanline with its actual coverage next door.
  const row = image.getContext('2d').getImageData(0, 540, 2160, 1).data;
  const samples = Array.from({length: 17}, (_, i) => {
    const target = 6 + 249 * i / 16;
    let best = 0;
    for (let j = 4; j < 1080 * 4; j += 4) {
      if (Math.abs(row[j] - target) < Math.abs(row[best] - target)) best = j;
    }
    return best;
  });
  const focus = ease(5.8, 7) - ease(11.5, 12.5);
  const reveal = ease(8.5, 10.5) + 1 - ease(2, 3);
  for (const [i, j] of samples.entries()) {
    const x = 270 + (i - 8) * 28;
    const y = 849 - 18 * reveal;
    const size = 10 + (i === 8 ? 5 : -4) * focus;
    ctx.fillStyle = `rgb(${row[j]} ${row[j + 1]} ${row[j + 2]})`;
    ctx.beginPath();
    ctx.arc(x, y, size, 0, Math.PI * 2);
    ctx.fill();
    ctx.strokeStyle = i === 8 && focus ? lemon : '#ffffff55';
    ctx.lineWidth = i === 8 ? 1 + 3 * focus : 1;
    ctx.stroke();
    const cover = (row[j + 1080 * 4] - 6) / 249;
    ctx.fillStyle = lemon;
    ctx.beginPath();
    ctx.arc(x, 872, 14 * Math.sqrt(cover) * reveal, 0, Math.PI * 2);
    ctx.fill();
  }
  text('Dark', 34, 922, 22, ivory);
  text('Light', 506, 922, 22, ivory, 'right');
  text(reveal > .5 ? 'Foam' : 'Halfway', 270, 922, 22, lemon, 'center');
}
