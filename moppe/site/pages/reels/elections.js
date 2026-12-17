export const duration = 24;
export const beats = [
  [0, 'Two voices ask', 'for one beat.'],
  [2.5, 'Gold has priority.', 'It sings all six.'],
  [5, 'Only then', 'can mint sing.'],
  [8, 'Add a third rule.', 'It waits for a note.'],
  [10.8, 'It hears gold…', 'and bans a repeat.'],
  [13.5, 'Mint sings next.', 'Now it’s blocked.'],
  [16.3, 'A veto beats', 'even top priority.'],
  [20.5, 'The one silent rule', 'wrote the rhythm.'],
];

const night = '#171329', cream = '#fff3e2', red = '#ff635c';
const voices = ['#ffc453', '#52efd0'];
const times = [10.5, 13.5, 16, 17, 17.7, 18.4, 19, 19.6, 20.2, 20.8, 21.4, 22];

function score(trace, veto) {
  const notes = trace([12, 1, veto, 0]);
  // The high voice sits above the low one, opposite the trace lane order.
  return times.map((_, i) => [notes[4 * i + 1], notes[4 * i]]);
}

let scores;
export function draw(ctx, t, {trace, text, ease, caption}) {
  scores ??= [score(trace, 0), score(trace, 1)];
  const listening = ease(8, 9);
  const run = t >= 8 ? 1 : 0;
  const strikes = run ? times : times.map((_, i) => 1.8 + i * .5);
  const n = strikes.findLastIndex(start => start <= t);
  const age = n < 0 ? Infinity : t - strikes[n];
  const hit = Math.exp(-4 * age);
  const winner = scores[run][n]?.indexOf(2);
  const next = scores[run][n + 1];
  ctx.fillStyle = night;
  ctx.fillRect(0, 0, 540, 960);
  text('Moppe', 32, 54, 28, cream);
  text('NXT   /   ELECTIONS', 508, 52, 17, cream, 'right');
  caption(30, 143, 46, cream, t < 5 ? voices[0] : t < 8 ? voices[1] : '#d4b7ff');

  function circle(x, y, r, color, width = 0) {
    ctx.beginPath();
    ctx.arc(x, y, r, 0, 2 * Math.PI);
    if (width) {
      ctx.strokeStyle = color;
      ctx.lineWidth = width;
      ctx.stroke();
    } else {
      ctx.fillStyle = color;
      ctx.fill();
    }
  }

  voices.forEach((color, v) => {
    const y = 337 + 290 * v;
    const active = winner === v;
    const pulse = active ? hit : 0;
    const done = !next?.[v];
    const block = next?.[v] === -1 ? ease(strikes[n] + .28, strikes[n] + .5) : 0;
    const release = scores[run][n]?.[v] === -1 ? 1 - ease(strikes[n], strikes[n] + .18) : 0;
    const request = done ? pulse : 1;
    ctx.save();
    ctx.translate(270, y);
    for (let j = -12; j <= 12; ++j) {
      ctx.strokeStyle = color;
      ctx.globalAlpha = j ? .14 + pulse * .44 : .9;
      ctx.lineWidth = j ? 1.2 : 3;
      ctx.beginPath();
      const amp = j * (3 + 1.4 * Math.cos(3 * t + v)) +
        84 * pulse * Math.sin(t * (v ? 16 : 24) + j * .24);
      ctx.moveTo(-280, 0);
      ctx.bezierCurveTo(-140, amp, 140, amp, 280, 0);
      ctx.stroke();
    }
    ctx.globalAlpha = 1;
    const r = 6 + 45 * request + pulse * 13;
    circle(0, 0, r, night);
    circle(0, 0, r, color, 4);
    if (active) {
      ctx.globalAlpha = Math.min(1, pulse * 4);
      circle(0, 0, r, color);
      circle(0, 0, 60 + 60 * (1 - pulse), color, 2);
    }
    ctx.globalAlpha = Math.max(block, release);
    ctx.rotate(Math.PI / 4);
    ctx.fillStyle = red;
    ctx.fillRect(-42, -5, 84, 10);
    ctx.fillRect(-5, -42, 10, 84);
    ctx.restore();
    text(v ? 'Mint' : 'Gold', 32, y - 66, 22, color);
    const label = block > .5 ? 'Blocked' : pulse > .1 ? 'Sings' : done ? 'Done' : 'Asks';
    text(label, 508, y - 66, 22, block > .5 ? red : color, 'right');
  });

  // The listener looks towards the elected voice, never joining the score.
  ctx.save();
  ctx.translate(270, 482);
  ctx.scale(1, listening);
  ctx.fillStyle = '#d4b7ff';
  ctx.beginPath();
  ctx.moveTo(-70, 0);
  ctx.quadraticCurveTo(0, -74, 70, 0);
  ctx.quadraticCurveTo(0, 74, -70, 0);
  ctx.fill();
  const look = n < 0 ? 0 : (winner ? 1 : -1) * 11;
  circle(0, look, 24, night);
  circle(0, look, 12 + 8 * hit, voices[winner] ?? cream);
  text('Listener', -92, 7, 21, cream, 'right');
  text(n < 0 ? 'Waiting' : 'No repeats', 92, 7, 21, cream);
  ctx.restore();

  scores.forEach((pairs, k) => {
    if (k > run) return;
    const y = 817 - listening * 65 + k * 123;
    text(k ? 'With veto' : 'Priority alone', 32, y, 21, cream);
    pairs.forEach((pair, i) => {
      const x = 55 + i * 39;
      const v = pair.indexOf(2);
      const filled = k < run || i <= n;
      circle(x, y + 44 + (filled ? v * 24 - 12 : 0),
        filled ? 14 + (k === run && i === n ? 5 * hit : 0) : 3,
        filled ? voices[v] : '#968ba6');
    });
  });
}
