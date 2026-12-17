export const duration = 20;
export const beats = [
  [0, 'Watch the sand', 'in the gap.'],
  [3, 'Each grain looks', 'for nearby stones.'],
  [6, 'Shorten', 'its reach.'],
  [9, 'The middle', 'lights up.'],
  [11.5, 'A thin rim', 'stays dark.'],
  [14, 'Reach farther…', 'Both stones count.'],
  [17, 'The gap fills', 'with shade again.'],
];

const ink = '#193f41';
const rust = '#913815';

export function draw(ctx, t, {render, text, ease, caption}) {
  const radius = 1.6 - 1.4 * (ease(6.2, 8.9) - ease(14.3, 17));
  const image = render([radius, 1, 0, 0], [radius, 0, 0, 0]);

  // Centre both views on the sand halfway between the two rims. The
  // larger stone pushes that midpoint 10 cm towards the smaller one.
  const angle = Math.atan2(.45, 1.11);
  const x = 540 + 300 * (-.005 + .1 * Math.cos(angle));
  const y = 540 + 300 * (.045 + .1 * Math.sin(angle));
  ctx.fillStyle = '#f0d9b0';
  ctx.fillRect(0, 0, 540, 960);
  ctx.drawImage(image, 0, 0, 1080, 1080, 270 - x / 2, 472 - y / 2, 540, 540);
  text('Moppe', 32, 55, 28, ink);
  text('OCCLUSION RADIUS', 508, 53, 17, rust, 'right');
  caption(30, 132, 49, ink, rust);

  ctx.save();
  ctx.translate(270, 472);
  const reach = 150 * radius;
  ctx.globalAlpha = ease(2.5, 3.8) - ease(9, 10) + ease(14, 15) - ease(17, 18);
  ctx.strokeStyle = ink;
  ctx.lineWidth = 2;
  ctx.beginPath();
  ctx.arc(0, 0, reach, 0, Math.PI * 2);
  ctx.stroke();
  ctx.fillStyle = ink;
  ctx.fillRect(-1, -reach, 2, reach);
  ctx.beginPath();
  ctx.arc(0, 0, 5, 0, Math.PI * 2);
  ctx.fill();
  ctx.fillRect(-51, -reach - 19, 102, 38);
  text(`${Math.round(radius * 100)} cm`, 0, -reach + 8, 23, '#fff3d9', 'center');
  ctx.restore();

  // Rotate the close-up so the shortest path across the gap runs level.
  text('The gap', 32, 766, 24, ink);
  text('× 8', 508, 766, 24, ink, 'right');
  ctx.save();
  ctx.beginPath();
  ctx.roundRect(32, 784, 476, 132, 66);
  ctx.clip();
  ctx.translate(270, 850);
  ctx.rotate(-angle);
  ctx.drawImage(image, x - 75, y - 75, 150, 150, -300, -300, 600, 600);
  ctx.restore();
  const focus = ease(9, 9.7) - ease(13, 14);
  const spread = 98 * ease(11.4, 12.3);
  ctx.globalAlpha = focus;
  for (const side of [-1, 1]) {
    ctx.fillStyle = ink;
    ctx.fillRect(268 + side * (12 + spread), 777, 4, 24);
    ctx.fillRect(268 + side * (12 + spread), 899, 4, 24);
  }
}
