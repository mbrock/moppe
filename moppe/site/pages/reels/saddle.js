export const duration = 21;
export const beats = [
  [0, 'How high is', 'the middle?'],
  [3, 'Two high corners.', 'Two at sea level.'],
  [6, 'Blend all four:', 'half a metre.'],
  [9, 'Join the low corners', 'with a straight edge.'],
  [12, 'Two flat triangles.', 'Now it’s zero.'],
  [15, 'Switch in one go?', 'The ground jumps.'],
  [17.5, 'Instead, ease it down', 'as you move away.'],
];

const paper = '#faf1d8';
const ink = '#102e44';
const green = '#077867';

export function draw(ctx, t, {render, text, ease, caption}) {
  // First cut between the two meshes, then let the shader morph.
  const coarse = (t >= 10.8 && t < 15.5) || (t >= 16.1 && t < 16.8);
  const morph = ease(17.8, 20.5);
  const image = render([1, 48 + 24 * morph, 0, +coarse]);
  ctx.fillStyle = paper;
  ctx.fillRect(0, 0, 540, 960);
  text('Moppe', 32, 52, 28, ink);
  text('TERRAIN  /  HEIGHT', 508, 51, 17, green, 'right');
  caption(32, 116, t < 3 ? 52 : 43, ink, green);

  // Rotate the map so the low diagonal lines up with its profile.
  ctx.save();
  ctx.translate(270, 454);
  ctx.rotate(Math.PI / 4);
  const side = 440 / Math.SQRT2;
  ctx.drawImage(image, -side / 2, -side / 2, side, side);
  ctx.restore();
  text('1 m', 270, 221, 24, ink, 'center');
  text('1 m', 270, 702, 24, ink, 'center');
  for (const x of [50, 490]) {
    text('0', x, 425, 24, ink, 'center');
    ctx.strokeStyle = '#102e4460';
    ctx.setLineDash([3, 5]);
    ctx.beginPath();
    ctx.moveTo(x, 454);
    ctx.lineTo(x, 867);
    ctx.stroke();
  }
  ctx.setLineDash([]);
  ctx.strokeStyle = paper;
  ctx.lineWidth = 3;
  ctx.beginPath();
  ctx.moveTo(50, 454);
  ctx.lineTo(50 + 440 * ease(.4, 2.4), 454);
  ctx.stroke();

  // Along the diagonal the two high corners contribute u(1-u) each.
  // A quadratic Bézier with a control point twice the peak traces it.
  const cm = coarse ? 0 : 50 * (1 - morph);
  const peak = cm * 2;
  ctx.fillStyle = ink;
  ctx.fillRect(50, 867, 440, 3);
  ctx.beginPath();
  ctx.moveTo(50, 867);
  ctx.quadraticCurveTo(270, 867 - 2 * peak, 490, 867);
  const wash = ctx.createLinearGradient(0, 767, 0, 867);
  wash.addColorStop(0, '#38b09c');
  wash.addColorStop(1, ink);
  ctx.fillStyle = wash;
  ctx.fill();
  ctx.strokeStyle = ink;
  ctx.stroke();
  for (const [x, y] of [[270, 454], [270, 867 - peak]]) {
    ctx.beginPath();
    ctx.arc(x, y, 8, 0, Math.PI * 2);
    ctx.fillStyle = ink;
    ctx.fill();
    ctx.strokeStyle = paper;
    ctx.stroke();
  }
  text(t < 6 ? '?' : `${Math.round(cm)} cm`, 270, 847 - peak, 33, ink, 'center');
  text('Sea level', 50, 909, 22, ink);
  text(cm === 0 ? 'Two triangles' : 'Fine grid', 490, 909, 22, green, 'right');
}
