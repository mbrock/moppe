export const duration = 20;
export const beats = [
  [0, 'The ground splits', 'as you approach.'],
  [3, 'Watch the square', 'in the sights.'],
  [6, 'One square becomes', 'sixteen patches.'],
  [9, 'Orange gets the', 'finest mesh.'],
  [12, 'Now fly up.', 'Watch the circle.'],
  [16, 'At 72 metres,', 'no more orange.'],
];

const navy = '#101b30';
const white = '#fff7e8';
const orange = '#ffa63d';

export function draw(ctx, t, {render, ease, text, caption}) {
  const east = -210 + 127 * ease(.2, 4.6) + 24 * ease(5, 6.4)
    + 209 * ease(7.3, 11.9);
  const altitude = 72 * ease(12.5, 16.3);
  const image = render([east, altitude, 4, 0]);
  ctx.fillStyle = navy;
  ctx.fillRect(0, 0, 540, 960);
  text('Moppe', 32, 52, 28, white);
  text('TERRAIN  /  DETAIL', 508, 51, 17, orange, 'right');
  caption(32, 121, 46, white, orange);
  ctx.drawImage(image, 540, 0, 1080, 1080, 0, 210, 540, 540);

  // The shader spans 2048 metres vertically at 1×. Intersect the
  // camera's 72 m sphere with the flat ground beneath it.
  const scale = 540 * 4 / 2048;
  ctx.save();
  ctx.beginPath();
  ctx.rect(0, 210, 540, 540);
  ctx.clip();
  ctx.translate(270, 480);
  ctx.strokeStyle = navy;
  ctx.lineWidth = 4;
  ctx.globalAlpha = ease(2.6, 3.4) - ease(7, 7.8);
  const side = 128 * scale;
  for (let i = 0; i < 4; i++) {
    ctx.beginPath();
    ctx.moveTo(-3, 26);
    ctx.lineTo(-3, -3);
    ctx.lineTo(26, -3);
    ctx.stroke();
    ctx.translate(side, 0);
    ctx.rotate(Math.PI / 2);
  }
  ctx.globalAlpha = ease(3.7, 4.6) - ease(16.1, 16.3);
  ctx.lineWidth = 2;
  ctx.setLineDash([6, 4]);
  ctx.beginPath();
  ctx.arc(east * scale, 0, scale * Math.sqrt(72 ** 2 - altitude ** 2), 0, 2 * Math.PI);
  ctx.stroke();
  ctx.restore();

  // Side view of the same sphere. Its chord is the circle above.
  const x = 270 + east * .65;
  const y = 883 - altitude * .8;
  ctx.beginPath();
  ctx.arc(x, y, 72 * .8, 0, 2 * Math.PI);
  ctx.fillStyle = '#ffffff12';
  ctx.fill();
  ctx.strokeStyle = white;
  ctx.setLineDash([4, 4]);
  ctx.stroke();
  ctx.setLineDash([]);
  ctx.fillStyle = navy;
  ctx.fillRect(0, 883, 540, 77);
  ctx.fillStyle = '#778491';
  ctx.fillRect(32, 882, 476, 2);
  const reach = .8 * Math.sqrt(72 ** 2 - altitude ** 2);
  ctx.fillStyle = orange;
  ctx.fillRect(x - reach, 880, reach * 2, 6);
  ctx.beginPath();
  ctx.arc(x, y, 8, 0, 2 * Math.PI);
  ctx.fillStyle = navy;
  ctx.fill();
  ctx.lineWidth = 3;
  ctx.stroke();
  text('Camera height', 32, 925, 23, white);
  text(`${Math.floor(altitude)} m`, 508, 925, 27, orange, 'right');
}
