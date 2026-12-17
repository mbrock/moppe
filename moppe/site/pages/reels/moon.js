export const duration = 20;
export const beats = [
  [0, 'How much moon', 'is in a crescent?'],
  [3, 'Swing the sun', 'to the other side.'],
  [6, 'The light moves.', 'The face stays put.'],
  [9, 'Now line up the sun', 'behind the moon.'],
  [12, 'Watch the bright star', 'on the right.'],
  [16, 'The whole moon', 'still blocks starlight.'],
];

export function draw(ctx, t, {render, ease, caption, text}) {
  const angle = 52 + 38 * ease(.4, 2.8) - 180 * ease(3.4, 6.6)
    + 90 * ease(9, 11.6) + 52 * ease(17, 19.8);
  // This patch of sky has a bright star crossing the lower right limb.
  const rotation = 6.55 + 2.35 * ease(13, 19.6);
  const image = render([angle, rotation, .091, 0]);
  ctx.drawImage(image, 776.25, 0, 607.5, 1080, 0, 0, 540, 960);
  const ice = '#f3f5ff', blue = '#91bfff';
  ctx.shadowColor = '#000';
  ctx.shadowBlur = 12;
  text('Moppe', 32, 52, 28, ice);
  text('LUNAR PHASES', 508, 50, 17, blue, 'right');
  caption(30, 147, 41, ice, blue);

  // A fixed reticle gives the dim limb a reference as the stars cross it.
  ctx.translate(270, 480);
  ctx.globalAlpha = 1 - ease(11, 12) + ease(17.5, 19);
  ctx.strokeStyle = blue;
  ctx.lineWidth = 2;
  for (let i = 0; i < 48; i++) {
    ctx.beginPath();
    ctx.moveTo(0, 203);
    ctx.lineTo(0, i % 12 === 0 ? 226 : i % 3 === 0 ? 215 : 207);
    ctx.stroke();
    ctx.rotate(Math.PI / 24);
  }
  ctx.globalAlpha = 1;
  text('Sun separation', 0, 340, 21, blue, 'center');
  text(`${Math.abs(Math.round(angle))}°`, 0, 401, 56, ice, 'center');
}
