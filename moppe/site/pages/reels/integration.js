export const duration = 20;
export const beats = [
  [0, 'Same jump.', 'Different heights?'],
  [3.5, 'One big step', 'per picture.'],
  [6.5, 'Or six little ones', 'in the same time.'],
  [10, 'Gravity gets', 'five more turns.'],
  [13.5, 'Now draw 120', 'pictures a second.'],
  [17, 'Same steps.', 'Same jump.'],
];

const ink = '#211933', white = '#fffaef';
const colors = ['#ff9774', '#b7a4ff'];
const runs = {};

export function draw(ctx, t, {trace, text, caption, ease}) {
  const fps = t < 13.5 ? 20 : 120;
  const rows = runs[fps] ??= trace([1, fps, 0, 0]);
  const time = ease(0, 3.5) - ease(3.5, 4.3) + .4 * ease(4.5, 11)
    - .4 * ease(12.5, 13.5) + ease(14, 19.5);
  const tick = Math.round(time * fps);
  ctx.fillStyle = ink;
  ctx.fillRect(0, 0, 540, 960);
  text('Moppe', 32, 55, 28, white);
  text('JUMP TIMING', 508, 54, 17, white, 'right');
  caption(30, 139, 52, white, colors[1]);
  for (let i = 0; i <= 4; i++) {
    const y = 733 - i * 100;
    ctx.fillStyle = '#ffffff38';
    ctx.fillRect(32, y, 476, 1);
    text(`${30 * i} cm`, 270, y - 10, 18, white, 'center');
  }
  for (const j of [0, 1]) {
    const x = 133 + j * 274;
    const height = i => 500 * rows[4 * (1 + i) + j];
    const top = 733 - height(tick);
    ctx.fillStyle = colors[j];
    ctx.globalAlpha = .38;
    for (let i = 0; i <= tick; i++) {
      ctx.fillRect(x - 41, 733 - height(i), 82, 2);
    }
    ctx.globalAlpha = 1;
    ctx.beginPath();
    ctx.roundRect(x - 44, top - 56, 88, 56, [42, 42, 6, 6]);
    ctx.fill();
    ctx.fillStyle = ink;
    for (const dx of [-11, 7]) ctx.fillRect(x + dx, top - 32, 5, 14);
    ctx.fillRect(x - 49, top - 94, 98, 34);
    text(`${Math.round(height(tick) * .3)} cm`, x, top - 68, 26, colors[j], 'center');
    const steps = j ? 120 / fps : 1;
    text(steps === 1 ? '1 step' : '6 steps', x, 795, 27, colors[j], 'center');
    for (let k = 0; k < steps; k++) {
      ctx.fillStyle = colors[j];
      ctx.fillRect(x - 90 + k * 180 / steps, 815, 180 / steps - 4, 18);
    }
  }
  text(`${fps} pictures / s`, 32, 916, 26, white);
  text(`${(tick / fps).toFixed(2)} s`, 508, 916, 26, white, 'right');
}
