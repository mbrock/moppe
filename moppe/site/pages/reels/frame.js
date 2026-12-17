export const duration = 20;
export const beats = [
  [0, 'Keep an eye on', 'the white ring.'],
  [3, 'Cut the lake to', '32 pixels across.'],
  [6.5, 'Blocky sunset.', 'Perfect circle.'],
  [9, 'Now turn down', 'the exposure.'],
  [12.5, 'Only the lower', 'lake goes dark.'],
  [16, 'The game adds', 'the ring last.'],
];

const paper = '#fff2d9';
const ink = '#191723';
export function draw(ctx, t, {render, text, ease, caption}) {
  const detail = 1 - ease(3, 6) + ease(16.2, 19.6);
  const width = 8 * Math.round(4 * Math.pow(20, detail));
  const exposure = -4 * (ease(9.6, 12.4) - ease(16.2, 19.6));
  const image = render([width, 9, 0, 0], [width, 9, exposure, 1]);
  ctx.fillStyle = ink;
  ctx.fillRect(0, 0, 540, 960);
  for (const i of [0, 1]) {
    const y = 76 + i * 486;
    ctx.drawImage(image, i * 1080, 218, 1080, 644, 0, y, 540, 322);
  }
  text('Moppe', 32, 51, 28, paper);
  text('ANATOMY OF A FRAME', 508, 49, 17, paper, 'right');
  caption(32, 471, 40, paper);
  text('Scene', 508, 458, 21, paper, 'right');
  text(`${width} px`, 508, 499, 27, '#ffb668', 'right');
  text('Display + sight', 32, 931, 23, paper);
  text(`${exposure.toFixed(1)} EV`, 508, 931, 25, '#ffb668', 'right');
}
