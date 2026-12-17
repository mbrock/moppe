export const duration = 20;
export const beats = [
  [0, 'Why does hazel', 'grow in patches?'],
  [3, 'Start with dry soil.', 'Now add water.'],
  [6, 'Gold marks places', 'hazel could grow.'],
  [9, 'Neighbours share', 'similar odds.'],
  [12, 'Each spot gets', 'its own roll.'],
  [15, 'One hazel here.', ''],
  [17, 'Three in a', 'smaller patch.'],
];

const gold = '#ffc23b';
const paper = '#faf5db';

export function draw(ctx, t, {render, text, ease, caption}) {
  const wet = .4 * (1 - ease(2, 3.2) + ease(4.1, 6.3));
  const zoom = ease(7.5, 10);
  const size = 540 * Math.pow(2.2, zoom);
  ctx.fillStyle = '#101e22';
  ctx.fillRect(0, 0, 540, 960);
  text('Moppe', 32, 54, 28, paper);
  text('THICKETS', 508, 52, 17, gold, 'right');
  caption(32, 136, 44, paper, gold);

  const shrubs = t < 2 || t >= 14.8;
  const image = render([wet, .24, .1, +shrubs]);
  ctx.save();
  ctx.beginPath();
  ctx.rect(0, 226, 540, 540);
  ctx.clip();
  ctx.translate(270, 496);
  ctx.drawImage(image, -size, -size / 2, size * 2, size);
  if (t >= 12.6 && !shrubs) {
    const edge = 540 * ease(12.6, 14.8) - 270;
    ctx.beginPath();
    ctx.rect(-270, -270, edge + 270, 540);
    ctx.clip();
    ctx.drawImage(render([wet, .24, .1, 1]), -size, -size / 2, size * 2, size);
    ctx.fillStyle = gold;
    ctx.fillRect(edge - 2, -270, 2, 540);
  }
  ctx.restore();

  for (const [x, y, start] of [[263, 549, 15], [445, 608, 17]]) {
    ctx.beginPath();
    ctx.strokeStyle = gold;
    ctx.lineWidth = 3;
    ctx.arc(x, y, 56 * ease(start, start + .5), 0, Math.PI * 2);
    ctx.stroke();
  }

  // Keep the crop in context on the full pasture-to-woodland map.
  ctx.drawImage(image, 158, 805, 224, 112);
  const side = 112 * 540 / size;
  ctx.strokeStyle = paper;
  ctx.lineWidth = 2;
  ctx.strokeRect(270 - side / 2, 861 - side / 2, side, side);
  text('Pasture', 32, 869, 23, paper);
  text('Shade', 508, 869, 23, paper, 'right');
}
