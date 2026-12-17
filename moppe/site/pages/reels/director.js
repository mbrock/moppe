export const duration = 21;
export const beats = [
  [0, 'Same ride.', 'Two worlds.'],
  [3, 'Open the menu', 'in both.'],
  [6, 'Alone, you pause', 'the whole world.'],
  [8.5, 'Shared time', 'vetoes pause.'],
  [11, 'The menu takes', 'input. You coast.'],
  [13.5, 'Close the menu.', 'You steer again.'],
  [18, 'Six ticks behind.', 'No catching up.'],
];

const ink = '#241d3c', cream = '#fff5cd';
const turn = Math.PI * 2;

function ride(ctx, ticks) {
  const sky = ctx.createLinearGradient(0, 0, 0, 290);
  sky.addColorStop(0, '#ab9bc9');
  sky.addColorStop(.55, '#ffad8a');
  sky.addColorStop(1, '#ffe194');
  ctx.fillStyle = sky;
  ctx.fillRect(0, 0, 540, 350);

  // The clock is the sun. The scenery scrolls only in world time.
  ctx.save();
  ctx.translate(405, 101);
  ctx.scale(.88, .88);
  ctx.fillStyle = cream;
  ctx.beginPath();
  ctx.arc(0, 0, 78, 0, turn);
  ctx.fill();
  ctx.fillStyle = ink;
  for (let i = 0; i < 12; ++i) {
    ctx.rotate(turn / 12);
    ctx.fillRect(-1.5, -71, 3, 9);
  }
  ctx.rotate(ticks * turn / 12);
  ctx.fillRect(-3, -55, 6, 56);
  ctx.beginPath();
  ctx.arc(0, 0, 7, 0, turn);
  ctx.fill();
  ctx.restore();

  ['#ca7780', '#905579', '#553760'].forEach((color, layer) => {
    ctx.fillStyle = color;
    ctx.beginPath();
    ctx.moveTo(0, 350);
    for (let x = 0; x <= 540; x += 3) {
      const u = x + ticks * (layer + 1) ** 2 * 3;
      const y = 205 + layer * 32 + 22 * Math.sin(u * .014 + layer * 4)
        + 10 * Math.sin(u * .036) + 4 * Math.sin(u * .09);
      ctx.lineTo(x, y);
    }
    ctx.lineTo(540, 350);
    ctx.fill();
  });
  ctx.fillStyle = ink;
  for (let i = 0; i < 28; ++i) {
    const x = 71 * i - ticks * 102;
    const h = 78 + 30 * Math.cos(i * 7) + 20 * Math.sin(i * 3);
    ctx.fillRect(x - 2, 306 - h, 4, h);
    for (let j = 0; j < 3; ++j) {
      const y = 305 - h + j * h * .21;
      const w = h * (.1 + .045 * j);
      ctx.beginPath();
      ctx.moveTo(x, y);
      ctx.lineTo(x - w, y + .46 * h);
      ctx.lineTo(x + w, y + .46 * h);
      ctx.fill();
    }
  }
  ctx.fillRect(0, 303, 540, 47);
  ctx.fillStyle = '#ffb888';
  for (let x = -ticks * 154; x < 540; x += 85) ctx.fillRect(x, 328, 46, 3);

  ctx.save();
  ctx.translate(195, 301);
  ctx.lineJoin = ctx.lineCap = 'round';
  for (const x of [-41, 41]) {
    ctx.fillStyle = ink;
    ctx.beginPath();
    ctx.arc(x, 0, 24, 0, turn);
    ctx.fill();
    ctx.strokeStyle = cream;
    ctx.lineWidth = 2;
    ctx.beginPath();
    ctx.arc(x, 0, 16, 0, turn);
    ctx.stroke();
  }
  function stroke(path, color, width) {
    ctx.strokeStyle = color;
    ctx.lineWidth = width;
    ctx.stroke(new Path2D(path));
  }
  stroke('M-41 0 L-24 -31 L0 -7 L25 -32 L41 0 M25 -32 L19 -51 L10 -51', cream, 7);
  stroke('M-46 -33 L-15 -33', ink, 10);
  stroke('M-21 -40 L0 -29 L-9 -8 L0 -8', ink, 12);
  stroke('M-23 -49 L-13 -75', '#ff592f', 25);
  stroke('M-15 -73 L-2 -54 L18 -51', ink, 10);
  stroke('M-49 -72 Q-71 -94 -110 -72', '#ff592f', 6);
  stroke('M-17 -81 L-49 -72', '#ff592f', 7);
  ctx.fillStyle = cream;
  ctx.beginPath();
  ctx.arc(-8, -97, 17, 0, turn);
  ctx.fill();
  stroke('M-5 -98 H7', ink, 8);
  ctx.restore();
}

let worlds;
export function draw(ctx, t, {trace, text, caption}) {
  worlds ??= [0, 1].map(connected => trace([0, 1, connected, 0]));
  const step = Math.min(12, Math.floor(t / 1.5) + 1);
  ctx.fillStyle = ink;
  ctx.fillRect(0, 0, 540, 960);
  worlds.forEach((world, i) => {
    const [end, coast, paused, menu] = world.subarray(step * 4);
    const start = world[(step - 1) * 4];
    const ticks = start + (end - start) * Math.min(1, t / 1.5 - step + 1);
    ctx.save();
    ctx.translate(0, 610 * i);
    ride(ctx, ticks);
    text(i ? 'Online' : 'Solo', 30, 62, 36, ink);
    text(paused ? 'Paused' : coast ? 'Coasting' : 'Steering', 32, 96, 25, ink);
    if (menu) {
      ctx.fillStyle = ink;
      for (let j = 0; j < 3; ++j) ctx.fillRect(32, 121 + j * 7, 23, 3);
      text('Menu open', 66, 138, 22, ink);
    }
    ctx.restore();
  });
  text('Moppe', 32, 402, 28, cream);
  text('NXT   /   PLAY DIRECTOR', 508, 400, 17, cream, 'right');
  caption(29, 494, 46, cream, '#ffad8a');
}
