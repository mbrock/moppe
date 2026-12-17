export const duration = 21;
export const beats = [
  [0, 'Can two walls', 'block more sky?'],
  [3, 'Look from', 'the gold dot.'],
  [6, 'A taller wall', 'rises behind it.'],
  [9.5, 'Twice as tall.', 'Same horizon.'],
  [12.5, 'Ten more cm…', 'Now it moves.'],
  [16, 'Take away', 'the little wall.'],
  [18.5, 'The same sky', 'is still hidden.'],
];

const gold = '#ffc245';
const blue = '#6bdbe0';
const paper = '#fcf6de';

export function draw(ctx, t, {render, text, ease, caption}) {
  const near = 30 * (1 - ease(16.3, 18));
  const far = 60 * ease(6.2, 9.2) + 10 * ease(13, 15);
  const image = render([near / 100, far / 100, 0, 0]);
  ctx.fillStyle = '#12242e';
  ctx.fillRect(0, 0, 540, 960);
  text('Moppe', 32, 57, 28, paper);
  text('AMBIENT OCCLUSION', 508, 55, 17, blue, 'right');
  caption(30, 162, 55, paper, gold);

  // Anchor the protractor and both distance marks at the shader’s eye.
  ctx.drawImage(image, 0, 0, 2160, 864, -25, 371, 600, 240);
  ctx.save();
  ctx.translate(35, 605);
  ctx.save();
  ctx.globalAlpha = ease(12.5, 13) - ease(15.6, 16);
  ctx.strokeStyle = paper;
  ctx.setLineDash([6, 6]);
  ctx.beginPath();
  ctx.moveTo(0, 0);
  ctx.lineTo(450, -225);
  ctx.stroke();
  ctx.restore();
  for (let i = 0; i <= 90; i++) {
    ctx.fillStyle = i % 5 ? '#68818a' : paper;
    ctx.globalAlpha = i < 25 ? ease(17.8, 18.5) : 1;
    ctx.fillRect(218, -.75, i % 5 ? 5 : i % 15 ? 11 : 19, 1.5);
    ctx.rotate(-Math.PI / 180);
  }
  ctx.strokeStyle = gold;
  ctx.lineWidth = 3;
  ctx.beginPath();
  ctx.arc(0, 0, 15 + 38 * ease(3, 5), 0, 2 * Math.PI);
  ctx.globalAlpha = ease(3, 3.4) - ease(3.6, 5);
  ctx.stroke();
  ctx.restore();

  for (const [distance, height] of [[60, near], [120, far]]) {
    const x = 35 + distance * 3;
    ctx.fillStyle = paper;
    ctx.fillRect(x - 1, 615, 2, 13);
    text(`${distance} cm`, x, 655, 21, paper, 'center');
    if (height > 8) {
      ctx.save();
      ctx.translate(x + 34, 596);
      ctx.rotate(-Math.PI / 2);
      ctx.globalAlpha = Math.max(0, Math.min(1, (height - 24) / 6));
      text(`${Math.round(height)} cm`, 0, 0, 21, '#12242e');
      ctx.restore();
    }
  }
  text('Distance from the dot', 35, 690, 19, '#aac2c6');

  // Enlarge the shader’s light meter, keeping its quarter divisions.
  ctx.drawImage(image, 216, 927, 1728, 90, 35, 794, 470, 54);
  text('Light blocked', 35, 778, 25, gold);
  text('Light left', 505, 778, 25, blue, 'right');
  for (let i = 0; i <= 4; i++) {
    text(`${25 * i}%`, 35 + i * 117.5, 878, 18, paper, 'center');
  }
}
