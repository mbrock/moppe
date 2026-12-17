export const duration = 21;
export const beats = [
  [0, 'This house', 'feels light.'],
  [3, 'Watch the', 'bottom stones.'],
  [6, 'Heavier?', 'We added shade.'],
  [9, 'Peel away', 'the house.'],
  [12, 'The shade climbs', 'past the stone…'],
  [15, '…and up', 'the red boards.'],
  [18, 'A little shade', 'gives it weight.'],
];

const brick = '#972f1d';
const ink = '#381d19';
const paper = '#fff3d7';

export function draw(ctx, t, {render, text, ease, caption}) {
  const strength = ease(3.5, 5.5) - ease(17.7, 18.4) + ease(18.7, 19.7);
  const image = render([strength, 1, 0, 0], [strength, 1, 1, 0]);
  const size = 870;
  const base = 615;
  ctx.fillStyle = paper;
  ctx.fillRect(0, 0, 540, 960);

  // Lift the colour layer along the two receding edges of the house.
  ctx.save();
  ctx.beginPath();
  ctx.moveTo(0, 245);
  ctx.lineTo(270, 353);
  ctx.lineTo(540, 245);
  ctx.lineTo(540, 938);
  ctx.lineTo(270, 830);
  ctx.lineTo(0, 938);
  ctx.clip();
  const peel = ease(9.2, 11.6) - ease(15.2, 17);
  for (const i of [1, 0]) {
    if (!i) {
      const y = 1050 - 700 * peel;
      ctx.beginPath();
      ctx.moveTo(0, y - 108);
      ctx.lineTo(270, y);
      ctx.lineTo(540, y - 108);
      ctx.lineTo(540, 0);
      ctx.lineTo(0, 0);
      ctx.clip();
    }
    ctx.drawImage(image, i * 1080, 0, 1080, 1080,
                  270 - size / 2, base - .61 * size, size, size);
  }
  ctx.restore();

  // Project heights with the same foreshortening as the demo’s wall.
  const metre = size / 5 * .916515;
  ctx.save();
  ctx.globalAlpha = ease(11.6, 12.2) - ease(17.3, 17.8);
  ctx.translate(195, base - .4 * 75);
  const height = .5 * ease(11.6, 12.6) + .6 * ease(13.1, 14.8);
  ctx.fillStyle = ink;
  ctx.fillRect(-1, 0, 2, -height * metre);
  for (const h of [0, .5, 1.1]) {
    if (h > height) continue;
    const y = -metre * h;
    ctx.fillStyle = ink;
    ctx.fillRect(-10, y - 1, 20, 2);
    ctx.fillStyle = paper;
    ctx.fillRect(-143, y - 19, 124, 37);
    text(h ? `${Math.round(h * 100)} cm` : 'Soil', -81, y + 8,
         24, ink, 'center');
  }
  ctx.restore();

  text('Moppe', 32, 55, 28, ink);
  text('CONTACT SHADOWS', 508, 53, 17, brick, 'right');
  caption(30, 147, t < 6 ? 62 : 46, ink, brick);
  text('Shade', 270, 875, 22, ink, 'center');
  for (let i = 0; i < 25; i++) {
    ctx.fillStyle = i < strength * 25 ? brick : '#d2bfa2';
    ctx.fillRect(171 + 8 * i, 890, 6, 23);
  }
}
