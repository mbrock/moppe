// The WebGPU leg of tools/record. Serve make web's output first (docs/web.md).
const {chromium, firefox} = require('playwright');
const {closeSync, openSync, readFileSync, writeFileSync} = require('node:fs');
const {once} = require('node:events');

const {env} = process;
const [, , width, height, ...args] = process.argv;
const audio = env.MOPPE_VIDEO_AUDIO === '1';
const first = Math.round(Number(env.MOPPE_VIDEO_START) * 60);
const fps = Number(env.MOPPE_VIDEO_FPS);
const count = Math.round(Number(env.MOPPE_VIDEO_SECONDS) * fps);
const stride = 60 / fps * Number(env.MOPPE_VIDEO_SPEED);
const controls = env.MOPPE_CONTROL_FILE
  ? readFileSync(env.MOPPE_CONTROL_FILE, 'utf8') : '';

async function record() {
  if (![30, 60].includes(fps) || !(count > 0 && first >= 0) ||
      !Number.isInteger(stride) || stride < 1)
    throw Error('Expected 30 or 60 fps, positive duration and integer speed');
  const url = new URL(`http://localhost:${env.MOPPE_WEB_PORT || 8080}/`);
  url.searchParams.set('args', args.join(' '));
  url.searchParams.set('MOPPE_VIDEO', 'canvas');
  const density = env.MOPPE_PIXELDENSITY === '2' ? 2 : 1;
  url.searchParams.set('MOPPE_PIXELDENSITY', String(density));
  if (audio) url.searchParams.set('MOPPE_VIDEO_AUDIO', '1');
  // Only scene settings belong in a URL, never local paths or credentials.
  for (const key of `ANIMAL_CAMERA CLOCK CRUISE_INTRO CRUISE_MACHINE CUSTOMIZER
      DAY DEMO DEMO_POST DEMO_ROAD DEMO_SEGMENT FLYOVER_SECONDS HUD OPENING
      POINT REEL_CUES RIDE_CAMERA RIDE_CAMERA_ANGLE ROUTE_GRAPH STORY STORY_TAKE VIDEO_START
      WALK WALK_CAMERA WALK_START_ONLY WEATHER`.split(/\s+/)) {
    const name = 'MOPPE_' + key;
    if (env[name]) url.searchParams.set(name, env[name]);
  }
  // Firefox needs a display even for software WebGPU. Use Xvfb on Linux.
  const browser = env.MOPPE_WEB_CHROME ?
    await chromium.launch({
      executablePath: env.MOPPE_WEB_CHROME,
      chromiumSandbox: true, headless: true,
      args: ['--enable-gpu', '--disable-renderer-backgrounding',
             '--disable-background-timer-throttling'],
    }) :
    await firefox.launch({headless: false, firefoxUserPrefs: {
      'dom.webgpu.enabled': true,
      'dom.webgpu.allow-in-parent': true,
      'gfx.webgpu.ignore-blocklist': true,
    }});
  let pcm;
  try {
    if (audio) pcm = openSync(env.MOPPE_VIDEO + '.f32', 'wx');
    const page = await browser.newPage({
      viewport: {width: +width, height: +height}, deviceScaleFactor: density,
    });
    page.on('console', message => console.error(message.text()));
    page.on('pageerror', error => console.error(error));
    await page.addInitScript(({controls, first, stride, count, audio}) => {
      window.moppeControls = controls;
      const queue = [];
      let pending, failure;
      let next = first;
      window.moppeFrame = (canvas, index, stereo, landed) => {
        if (failure) return;
        if (landed) {
          if (pending) queue.push(pending);
          queue.push({landed: true});
          return;
        }
        const offset = index - first;
        if (offset < 0 || offset >= count * stride) return;
        if (offset % stride === 0)
          pending = {png: canvas.toDataURL().split(',')[1], pcm: []};
        if (!pending) return;
        if (audio) {
          if (index !== next++ || stereo?.length !== 1600) {
            failure = 'Missing 48 kHz stereo block. Rebuild the WebGPU game.';
            return;
          }
          // Keep the 60 Hz blocks between images. One base64 string per
          // block avoids serializing thousands of individual JSON numbers.
          const bytes = new Uint8Array(stereo.buffer, stereo.byteOffset,
                                      stereo.byteLength);
          pending.pcm.push(btoa(String.fromCharCode(...bytes)));
        }
        if (!audio || offset % stride === stride - 1) {
          queue.push(pending);
          pending = null;
        }
      };
      window.nextFrame = () => {
        const error = document.querySelector('#moppe-failure,#moppe-unsupported');
        if (error || failure) throw Error(failure || error.textContent);
        return queue.shift();
      };
    }, {controls, first, stride, count, audio});
    const response = await page.goto(url.href);
    if (!response.ok()) throw Error(`Web build unavailable: ${response.status()}`);
    for (let i = 0; i < count; i++) {
      const frame = await page.waitForFunction(() => window.nextFrame(), null,
                                               {timeout: 180000});
      const packet = await frame.jsonValue();
      await frame.dispose();
      if (packet.landed) {
        if (!i) throw Error('The flight landed before the first frame.');
        break;
      }
      for (const block of packet.pcm)
        writeFileSync(pcm, Buffer.from(block, 'base64'));
      const png = Buffer.from(packet.png, 'base64');
      if (!process.stdout.write(png)) await once(process.stdout, 'drain');
    }
  } finally {
    if (pcm !== undefined) closeSync(pcm);
    await browser.close();
  }
}

record().catch(error => { console.error(error); process.exitCode = 1; });
