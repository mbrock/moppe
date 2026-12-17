export const duration = 20;
export const beats = [
  [0, 'Paint four ridges', 'the same green.'],
  [3, 'Add a little haze.', 'Watch them separate.'],
  [6.5, 'The farthest turns', 'almost sky blue.'],
  [10, 'The farther you look,', 'the more air you see.'],
  [13.5, 'Take the haze away.', 'Leave mist down low.'],
  [17, 'Drop into the valley.', 'Watch the gaps fill.'],
];

export function draw(ctx, t, {render, ease, text, caption}) {
  const haze = 2.6 * (ease(3, 6.2) - ease(13.5, 15));
  const height = 600 * (1 - ease(16.6, 19.6));
  const image = render([haze, height, 35, .24 * ease(15, 16.5)]);
  ctx.drawImage(image, -210, 0, 960, 960);
  const ink = '#11292d', cream = '#fff5d1';
  text('Moppe', 32, 53, 28, ink);
  text('VALLEY MIST', 508, 51, 17, ink, 'right');
  caption(30, 136, 42, ink);

  for (const [i, distance] of ['500 m', '1 km', '2 km', '4 km'].entries()) {
    ctx.globalAlpha = ease(4 + .55 * i, 4.6 + .55 * i) - ease(13, 13.6);
    const y = [877, 682, 536, 366][i];
    const colour = i === 3 ? ink : cream;
    ctx.fillStyle = colour;
    ctx.fillRect(0, y - 3, 38, 2);
    text(distance, 51, y + 6, 25, colour);
  }
  ctx.globalAlpha = ease(14, 15);
  const shade = ctx.createLinearGradient(0, 790, 0, 960);
  shade.addColorStop(0, '#11292d00');
  shade.addColorStop(1, ink);
  ctx.fillStyle = shade;
  ctx.fillRect(0, 790, 540, 170);
  text(`Eye height   ${Math.round(height)} m`, 32, 901, 26, cream);
}
