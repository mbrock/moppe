export const duration = 20;
export const beats = [
  [0, 'Where does autumn', 'start on a birch?'],
  [3, 'Gold at the top.', 'Olive below.'],
  [6, 'Sunlight? We haven’t', 'lit the tree yet.'],
  [9, 'Moppe gives high', 'leaves a head start.'],
  [13, 'Then each clump', 'gets its own timing.'],
  [16.5, 'Some hang on', 'to summer.'],
];

const paper = '#fff1cf';
const ink = '#422415';
const rust = '#a13e18';

function leaf(ctx, x, y, colour) {
  ctx.save();
  ctx.translate(x, y);
  ctx.rotate(.55);
  ctx.fillStyle = colour;
  ctx.beginPath();
  ctx.moveTo(0, 48);
  ctx.bezierCurveTo(-69, 28, -23, -23, 0, -62);
  ctx.bezierCurveTo(23, -23, 69, 28, 0, 48);
  ctx.fill();
  ctx.strokeStyle = ink;
  ctx.lineWidth = 2;
  ctx.beginPath();
  ctx.moveTo(0, 66);
  ctx.lineTo(0, -36);
  for (const side of [-1, 1]) {
    for (let i = 0; i < 3; i++) {
      ctx.moveTo(0, 31 - i * 18);
      ctx.lineTo(side * (25 - i * 5), 9 - i * 18);
    }
  }
  ctx.stroke();
  ctx.restore();
}

export function draw(ctx, t, {render, text, ease, caption}) {
  const autumn = .46 * (ease(.3, 3.7) - ease(7.2, 9) + ease(9, 12.8))
    + .10 * ease(15, 20);
  const clumps = ease(12.9, 15.3);
  const image = render([autumn, .3, clumps, 0], [autumn, .3, clumps, 1]);
  ctx.fillStyle = paper;
  ctx.fillRect(0, 0, 540, 960);
  text('Moppe', 32, 54, 28, ink);
  text('RUSKA', 508, 52, 17, rust, 'right');
  caption(32, 134, 45, ink, rust);

  // Lift the crown and trunk from the demo onto the specimen sheet.
  ctx.save();
  ctx.beginPath();
  ctx.arc(270, 432, 192, 0, 2 * Math.PI);
  ctx.rect(256, 580, 28, 129);
  ctx.clip();
  ctx.drawImage(image, 0, 0, 1080, 1080, -10, 194, 560, 560);
  ctx.restore();
  ctx.fillStyle = ink;
  ctx.fillRect(32, 708, 476, 2);

  // Each pressed leaf takes its colour from the centre of a marked clump.
  for (const [col, row, x, label] of [[7, 3, 80, 'Top'], [10, 13, 326, 'Base']]) {
    const u = (col + .5) / 20, v = (row + .5) / 20;
    const [r, g, b] = image.getContext('2d').getImageData(u * 1080, v * 1080, 1, 1).data;
    const px = u * 560 - 10, py = v * 560 + 194;
    const edge = col < 10 ? 48 : 492;
    ctx.strokeStyle = ink;
    ctx.lineWidth = 2;
    ctx.beginPath();
    ctx.arc(px, py, 10, 0, 2 * Math.PI);
    ctx.moveTo(px + Math.sign(edge - px) * 10, py);
    ctx.lineTo(edge, py);
    ctx.lineTo(edge, 708);
    ctx.stroke();
    leaf(ctx, x, 810, `rgb(${r} ${g} ${b})`);
    text(label, x + 55, 825, 32, ink);
  }
}
