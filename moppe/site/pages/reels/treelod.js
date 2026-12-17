export const duration = 22;
export const beats = [
  [0, 'Watch the lowest', 'branch jump.'],
  [3, 'Orange marks the', 'simpler tree.'],
  [6, 'This time, swap', 'pixel by pixel.'],
  [10, 'Look inside', 'the trunk.'],
  [13, 'Every pixel picks', 'exactly one tree.'],
  [16, 'No gaps for sky', 'to peek through.'],
  [19, 'No orange this time.', 'Spot the swap?'],
];

const ink = '#0c292e';
const paper = '#fff4dc';
const orange = '#ff993a';

export function draw(ctx, t, {render, text, ease, caption}) {
  const shared = t >= 6;
  const distance = 100 + 40 * (ease(.65, 2.9) - ease(4.6, 6)
    + .5 * ease(6.5, 10) + .5 * ease(13.3, 16) - ease(17.3, 19)
    + ease(19.3, 21.8));
  const image = render([distance, 960, +(t < 19), 0], [distance, 960, +(t < 19), 1]);
  ctx.fillStyle = ink;
  ctx.fillRect(0, 0, 540, 960);
  text('Moppe', 32, 54, 28, paper);
  text('TREE DETAIL', 508, 52, 17, orange, 'right');
  caption(32, 133, t < 19 ? 48 : 41, paper, t >= 3 && t < 6 ? orange : paper);

  // Travel from the full 112-pixel tree to twelve pixels across its base.
  const zoom = ease(10.4, 12.3) - ease(16.4, 17.7);
  const width = 1080 * Math.pow(12 / 112, zoom);
  ctx.imageSmoothingEnabled = false;
  ctx.drawImage(image, (shared ? 1080 : 0) + (1080 - width) / 2,
    .87 * (1080 - width), width, width, 0, 232, 540, 540);

  // A viewfinder on the branch that disappears at the hard cut.
  ctx.globalAlpha = 1 - ease(2.5, 3);
  ctx.strokeStyle = ink;
  ctx.lineWidth = 3;
  ctx.beginPath();
  ctx.arc(105, 667, 39, 0, 2 * Math.PI);
  ctx.stroke();
  ctx.globalAlpha = 1;

  text(shared ? 'Pixel by pixel' : 'Hard switch', 32, 830, 26, paper);
  text(`${Math.round(distance)} m`, 508, 830, 30, paper, 'right');
  for (let i = 0; i <= 40; i++) {
    ctx.fillStyle = i % 5 ? '#698889' : paper;
    ctx.fillRect(32 + i * 11.85, 860, 2, i % 5 ? 12 : 26);
  }
  ctx.fillStyle = orange;
  ctx.fillRect(29 + (distance - 100) * 11.85, 852, 8, 44);
}
