export const duration = 21;

const paper = '#fff4de';
const ink = '#26263a';
const mark = new Path2D(document.querySelector('.brand path').getAttribute('d'));
export const beats = [
  [0, 'One sunset.', 'Two skies.'],
  [3, 'Watch both', 'horizons.'],
  [6.5, 'Switch off', 'the sun disc.'],
  [9.5, 'The sky still', 'glows.'],
  [12.5, 'Face the sun:', 'a red glow.'],
  [16, 'Turn around:', 'a lilac band.'],
  [19, 'Same sky.', 'Same instant.'],
];

export function draw(ctx, t, {render, text, ease, caption}) {
  const elevation = 16 - 11 * ease(.4, 6.5) - 7 * ease(10, 14.8);
  const disc = 1 - ease(7.3, 8.6);
  const image = render([elevation, 1, disc, 0], [elevation, -1, disc, 0]);
  ctx.fillStyle = paper;
  ctx.fillRect(0, 0, 540, 960);
  ctx.save();
  ctx.translate(431, 480);
  ctx.globalAlpha = 1 - ease(2, 3);
  ctx.scale(2.5, 2.5);
  ctx.translate(-28, -20);
  ctx.fillStyle = '#df682e';
  ctx.fill(mark);
  ctx.restore();
  for (const i of [0, 1]) {
    const y = i * 578;
    ctx.drawImage(image, i * 1080, 226, 1080, 764, 0, y, 540, 382);
    const shade = ctx.createLinearGradient(0, y + 286, 0, y + 382);
    shade.addColorStop(0, '#10102500');
    shade.addColorStop(1, '#101025cf');
    ctx.fillStyle = shade;
    ctx.fillRect(0, y + 286, 540, 96);
    text(i ? 'Looking away' : 'Facing the sun', 32, y + 349, 24, paper);
    text(`Sun ${elevation.toFixed(1)}°`, 508, y + 349, 24, paper, 'right');

    // Pull a swatch from the same patch of sky in each view. The two
    // semicircles meet like the sun and its reflection in Moppe's mark.
    const sample = image.getContext('2d').getImageData(i * 1080 + 640, 686, 1, 1);
    const [r, g, b] = sample.data;
    const pick = ease(2.7 + i * .45, 4.2 + i * .45);
    const highlight = i ? ease(16, 16.7) - ease(18, 19) : ease(12.5, 13.2) - ease(15, 16);
    const x = 320 + 111 * pick;
    const cy = y + 230 + (478 + i * 4 - y - 230) * pick;
    ctx.save();
    ctx.globalAlpha = ease(2.5, 3.2);
    ctx.strokeStyle = paper;
    ctx.lineWidth = 1.5;
    ctx.beginPath();
    ctx.arc(320, y + 230, 8 + highlight * 10, 0, Math.PI * 2);
    ctx.stroke();
    ctx.beginPath();
    ctx.moveTo(320, y + 230);
    ctx.lineTo(x, cy);
    ctx.stroke();
    ctx.restore();
    ctx.fillStyle = `rgb(${r} ${g} ${b})`;
    ctx.beginPath();
    ctx.arc(x, cy, 70 * pick + 9 * highlight, Math.PI * (1 - i), Math.PI * (2 - i));
    ctx.fill();
  }

  caption(30, 465, t < beats[1][0] ? 50 : 43, ink);
  ctx.save();
  ctx.shadowColor = '#15152899';
  ctx.shadowBlur = 12;
  text('Moppe', 32, 54, 28, paper);
  text('AFTERLIGHT', 508, 52, 17, paper, 'right');
  ctx.restore();
}
