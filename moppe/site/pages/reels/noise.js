export const duration = 20;
export const beats = [
  [0, 'Can you make mist', 'out of squares?'],
  [3, 'Give each corner', 'a random shade.'],
  [6, 'Blend the four', 'inside each square.'],
  [9.5, 'Now let those pools', 'bend a finer pattern.'],
  [13, 'Two layers drift', 'at different speeds.'],
  [16, 'Run time backwards.', 'The mist comes back.'],
];

const cream = '#fff3d7';
export function draw(ctx, t, {render, text, ease, caption}) {
  const wind = 600 * (ease(12, 16) - ease(16, 19.5));
  const fine = t >= 9 ? 1 : 0;
  const image = render([6 / .0019, wind, fine, 0], [6 / .0019, wind, 1, fine]);
  const blend = fine ? ease(9.6, 11.9) : ease(6, 8.4);
  const size = 540 + 216 * (ease(.2, 3.2) - ease(7, 9));
  ctx.fillStyle = '#091b30';
  ctx.fillRect(0, 0, 540, 960);
  ctx.save();
  ctx.translate(270, 501);
  ctx.beginPath();
  ctx.rect(-270, -270, 540, 540);
  ctx.clip();
  ctx.scale(size / 6, size / 6);
  ctx.drawImage(image, 0, 0, 1080, 1080, -3, -3, 6, 6);
  ctx.globalAlpha = blend;
  ctx.drawImage(image, 1080, 0, 1080, 1080, -3, -3, 6, 6);
  // The stepped view stores each lattice value just below and right
  // of its junction. Pin those exact shades while the edges disappear.
  ctx.globalAlpha = ease(2, 3) - ease(8, 9);
  for (let i = 1; i < 6; ++i) {
    for (let j = 1; j < 6; ++j) {
      ctx.save();
      ctx.translate(i - 3, j - 3);
      ctx.beginPath();
      ctx.arc(0, 0, .095, 0, Math.PI * 2);
      ctx.strokeStyle = cream;
      ctx.lineWidth = .04;
      ctx.stroke();
      ctx.clip();
      ctx.drawImage(image, i * 180 + 2, j * 180 + 2, 1, 1, -.1, -.1, .2, .2);
      ctx.restore();
    }
  }
  ctx.restore();
  text('Moppe', 32, 54, 28, cream);
  text('VALUE NOISE', 508, 52, 17, cream, 'right');
  caption(32, 139, 43, cream);
  text('Wind time', 32, 839, 25, cream);
  text(`${Math.round(wind)} s`, 508, 839, 25, cream, 'right');
  for (let i = 0; i <= 60; ++i) {
    ctx.fillStyle = i * 10 <= wind ? cream : '#506679';
    ctx.fillRect(32 + i * 7.9, 864, 2, i % 6 ? 12 : 28);
  }
}
