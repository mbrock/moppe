export const duration = 21;
export const beats = [
  [0, 'How many ridges', 'can you see?'],
  [3, 'Add fog to reveal', 'the nearer one.'],
  [6, 'More air hides', 'the distant blue.'],
  [9, 'We write that rule', 'once in Luv.'],
  [12, 'Luv compiles it', 'four ways.'],
  [15.5, 'Here in the browser,', 'we use WGSL.'],
  [18, 'Turn down the fog.', 'Same program.'],
];

const ink = '#102b40';
const peach = '#ffca92';
const paper = '#fff1d9';
export function draw(ctx, t, {render, text, ease, caption}) {
  const fog = .65 * ease(2.7, 6) + .35 * ease(6.4, 8.5) - ease(18, 20.8);
  const scale = .0012 * fog;
  const image = render([scale, 0, 0, 0]);
  ctx.drawImage(image, 0, 0, 2160, 1080, 0, 124, 540, 448);
  ctx.drawImage(image, 0, 0, 1, 1, 0, 0, 540, 125);
  ctx.drawImage(image, 0, 1079, 1, 1, 0, 571, 540, 389);
  text('Moppe', 32, 54, 28, ink);
  text('LUV', 508, 52, 17, ink, 'right');
  caption(32, 138, 41, ink);

  const change = ease(8.8, 9.6);
  ctx.save();
  ctx.globalAlpha = 1 - change;
  text('Fog', 32, 654, 32, paper);
  for (let i = 0; i <= 40; ++i) {
    ctx.fillStyle = i < fog * 41 ? peach : '#ffffff42';
    ctx.fillRect(32 + 11.8 * i, 776 - i * 2, 5, 12 + i * 2);
  }
  text('Clear', 32, 834, 24, paper);
  text('Thick', 508, 834, 24, paper, 'right');
  ctx.restore();

  ctx.globalAlpha = change;
  text('Distance fog', 270, 628, 34, paper, 'center');
  const targets = [['MSL', 'Apple'], ['HLSL', 'Xbox'],
                   ['SPIR-V', 'Vulkan'], ['WGSL', 'Web']];
  for (const [i, [language, platform]] of targets.entries()) {
    const x = 90 + 120 * i;
    const start = 10 + .48 * i;
    const focus = i === 3 ? 1 : 1 - .66 * ease(15, 16);
    ctx.globalAlpha = focus * ease(start, start + 1);
    ctx.strokeStyle = peach;
    ctx.lineWidth = 2;
    ctx.beginPath();
    ctx.moveTo(270, 650);
    ctx.bezierCurveTo(270, 704, x, 681, x, 742);
    ctx.stroke();
    ctx.globalAlpha = focus * ease(start + .6, start + 1.5);
    ctx.save();
    ctx.beginPath();
    ctx.arc(x, 782, 41, 0, Math.PI * 2);
    ctx.clip();
    ctx.drawImage(image, 540, 0, 1080, 1080, x - 41, 741, 82, 82);
    ctx.restore();
    text(language, x, 860, 26, peach, 'center');
    text(platform, x, 892, 21, paper, 'center');
  }
}
