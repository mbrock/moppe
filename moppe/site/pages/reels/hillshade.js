export const duration = 21;
export const beats = [
  [0, 'Which slope', 'catches the sun?'],
  [3, 'Move the sun.', 'The left lights up.'],
  [6, 'Take the light away.', 'Keep the slopes.'],
  [9, 'Two colours record', 'which way they tilt.'],
  [12, 'Turn the sun again.', 'The map stays put.'],
  [15, 'Bring back the light.', 'Red faces right.'],
  [18, 'Now watch it', 'go dark.'],
];

const cream = '#fff1d4';
const sun = '#ffcb68';

export function draw(ctx, t, {render, ease, caption, text}) {
  const degrees = 180 * (ease(2, 5.7) + ease(11.5, 14.7) + ease(17.7, 20.8));
  const angle = degrees * Math.PI / 180;
  const packed = ease(6.5, 8) - ease(15.3, 16.5);
  const image = render([1.3, degrees % 360, 0, 1 - packed]);
  ctx.fillStyle = '#211529';
  ctx.fillRect(0, 0, 540, 960);
  text('Moppe', 32, 52, 28, cream);
  text('TERRAIN  /  LIGHT', 508, 51, 17, sun, 'right');
  caption(32, 117, t < 3 ? 49 : 44, cream, sun);

  function disc(x, y, r) {
    ctx.beginPath();
    ctx.arc(x, y, r, 0, Math.PI * 2);
  }
  ctx.save();
  ctx.translate(270, 456);
  ctx.strokeStyle = '#ffcb6866';
  disc(0, 0, 241);
  ctx.stroke();
  ctx.save();
  for (let i = 0; i < 48; i++) {
    ctx.fillStyle = '#ffcb6888';
    ctx.fillRect(227, -1, i % 4 ? 4 : 9, 2);
    ctx.rotate(Math.PI / 24);
  }
  ctx.rotate(angle);
  ctx.fillStyle = sun;
  ctx.shadowColor = sun;
  ctx.shadowBlur = 36;
  disc(241, 0, 17);
  ctx.fill();
  ctx.restore();
  disc(0, 0, 216);
  ctx.clip();
  ctx.drawImage(image, -216, -216, 432, 432);
  ctx.restore();

  // Keep both magnifiers on the same texels through the change of light.
  for (const sign of [-1, 1]) {
    const x = 270 + sign * 84;
    const lens = 270 + sign * 121;
    ctx.save();
    ctx.strokeStyle = cream;
    ctx.lineWidth = 2;
    disc(x, 456, 15);
    ctx.stroke();
    ctx.beginPath();
    ctx.moveTo(x, 471);
    ctx.lineTo(lens, 733);
    ctx.stroke();
    disc(lens, 810, 77);
    ctx.stroke();
    ctx.clip();
    ctx.drawImage(image, 1080 + sign * 420 - 75, 465, 150, 150,
      lens - 77, 733, 154, 154);
    ctx.restore();
    text(sign < 0 ? 'Faces left' : 'Faces right', lens, 924, 23, cream, 'center');
  }
}
