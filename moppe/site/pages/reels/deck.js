export const duration = 21;
export const beats = [
  [0, 'Can we draw', 'before the line?'],
  [3, 'Ten map tiles', 'take the CPU first.'],
  [6.4, 'Drawing finishes', '3 ms late.'],
  [9, 'Let the map yield', 'after each tile.'],
  [12, 'The frame gets', 'every other turn.'],
  [15.8, 'Frame ready.', 'Four tiles to go.'],
  [18.3, 'Same work.', '4 ms earlier.'],
];

const paper = '#fff4da', ink = '#192437', red = '#d93425';
const colors = ['#ffb325', '#5489ff', '#20ce96'];
const top = 278, pitch = 33, deadline = 13;

// Match each tile, pose update and draw call to its slot in both runs.
function slots(trace, batch) {
  const jobs = [[], [], []];
  trace([16, batch, deadline, 0]).forEach((job, i) => {
    if (i % 4 === 0) jobs[job].push(i / 4);
  });
  return jobs;
}

let first, second;
export function draw(ctx, t, {trace, text, ease, caption}) {
  first ??= slots(trace, 10);
  second ??= slots(trace, 1);
  const swap = ease(9.3, 11.5);
  // Hold the playhead at frame completion before finishing the map.
  const clock = t < 9 ? t - .6 : Math.min(t - 11.6, 4) + Math.max(0, t - 17.6);
  const elapsed = Math.max(0, Math.min(16, clock * 3));
  const finish = (t < 9 ? first : second)[2].at(-1) + 1;
  const ready = elapsed >= finish;
  ctx.fillStyle = paper;
  ctx.fillRect(0, 0, 540, 960);
  text('Moppe', 32, 54, 28, ink);
  text('NXT   /   FRAME BUDGET', 508, 52, 17, ink, 'right');
  caption(30, 135, 49, ink, t >= 6.4 && t < 9 ? red : ink);

  const line = top + deadline * pitch;
  ctx.fillStyle = '#ffdfc7';
  ctx.fillRect(0, line, 540, 3 * pitch);
  for (let i = 0; i <= 16; ++i) {
    const y = top + i * pitch;
    ctx.fillStyle = '#19243733';
    ctx.fillRect(86, y, 422, 1);
    if (i % 4 === 0 || i === deadline)
      text(i, 65, y + 7, 20, i === deadline ? red : ink, 'right');
  }
  text('ms', 65, 249, 19, ink, 'right');

  first.forEach((jobs, kind) => {
    const x = 88 + 142 * kind;
    text(['Map', 'Pose', 'Draw'][kind], x + 67, 249, 24, ink, 'center');
    ctx.fillStyle = colors[kind];
    ctx.fillRect(x, 258, 134, 5);
    jobs.forEach((start, j) => {
      const slot = start + (second[kind][j] - start) * swap;
      const fill = Math.min(1, Math.max(0, elapsed - slot));
      ctx.save();
      ctx.translate(x, top + pitch * slot + 2);
      ctx.beginPath();
      ctx.rect(0, 0, 134, 29);
      ctx.clip();
      ctx.fillStyle = colors[kind];
      ctx.globalAlpha = .28 + .72 * (ease(9, 9.5) - ease(11, 11.6));
      ctx.fillRect(0, 0, 134, 29);
      ctx.globalAlpha = 1;
      ctx.fillRect(0, 0, 134, 29 * fill);
      ctx.strokeStyle = ink;
      ctx.lineWidth = 2;
      ctx.globalAlpha = .25 + .75 * fill;
      ctx.beginPath();
      if (!kind) {
        // Contours continue through all ten strips when stacked.
        for (let r = 8; r < 270; r += 10) {
          ctx.moveTo(40 + r, 112 - j * 29);
          ctx.ellipse(40, 112 - j * 29, r, r * 1.5, 0, 0, 2 * Math.PI);
        }
      } else if (kind === 1) {
        for (let k = -30; k < 150; k += 24) {
          ctx.moveTo(k, 29);
          ctx.lineTo(k + 29, 0);
        }
      } else {
        ctx.arc(67, 43.5 - j * 29, 34, 0, 2 * Math.PI);
        ctx.fillStyle = ink;
        ctx.fill();
      }
      ctx.stroke();
      ctx.restore();
    });
  });
  ctx.fillStyle = red;
  ctx.fillRect(77, line - 2, 463, 4);
  const y = top + elapsed * pitch;
  ctx.fillStyle = ink;
  ctx.globalAlpha = 1 - ease(8.9, 9.3) + ease(11.4, 11.7);
  ctx.fillRect(80, y - 1, 428, 3);
  ctx.beginPath();
  ctx.moveTo(519, y - 9);
  ctx.lineTo(505, y);
  ctx.lineTo(519, y + 9);
  ctx.fill();
  ctx.globalAlpha = 1;

  text('Frame ready', 32, 861, 21, ink);
  text('Deadline', 508, 861, 21, red, 'right');
  text(ready ? `${finish} ms` : '…', 30, 918, 53, ink);
  text(`${deadline} ms`, 510, 918, 53, red, 'right');
}
