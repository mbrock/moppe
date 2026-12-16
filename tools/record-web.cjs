// The WebGPU leg of tools/record. Serve make web's output first (docs/web.md).
const {firefox} = require('playwright');
const {readFileSync} = require('node:fs');
const {once} = require('node:events');

const {env} = process;
const [, , width, height, ...args] = process.argv;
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
  url.searchParams.set('MOPPE_PIXELDENSITY', '1');
  // Only scene settings belong in a URL, never local paths or credentials.
  for (const key of `ANIMAL_CAMERA CLOCK CRUISE_INTRO CRUISE_MACHINE CUSTOMIZER
      DAY DEMO DEMO_POST DEMO_ROAD DEMO_SEGMENT FLYOVER_SECONDS HUD OPENING
      POINT REEL_CUES RIDE_CAMERA RIDE_CAMERA_ANGLE ROUTE_GRAPH STORY STORY_TAKE VIDEO_START
      WALK WALK_CAMERA WALK_START_ONLY WEATHER`.split(/\s+/)) {
    const name = 'MOPPE_' + key;
    if (env[name]) url.searchParams.set(name, env[name]);
  }
  // Firefox needs a display even for software WebGPU. Use Xvfb on Linux.
  const browser = await firefox.launch({headless: false, firefoxUserPrefs: {
    'dom.webgpu.enabled': true,
    'dom.webgpu.allow-in-parent': true,
    'gfx.webgpu.ignore-blocklist': true,
  }});
  try {
    const page = await browser.newPage({viewport: {width: +width, height: +height}});
    page.on('console', message => console.error(message.text()));
    page.on('pageerror', error => console.error(error));
    await page.addInitScript(({controls, first, stride, count}) => {
      window.moppeControls = controls;
      const queue = [];
      window.moppeFrame = (canvas, index) => {
        const i = (index - first) / stride;
        if (Number.isInteger(i) && i >= 0 && i < count)
          queue.push(canvas.toDataURL().split(',')[1]);
      };
      window.nextFrame = () => {
        const error = document.querySelector('#moppe-failure,#moppe-unsupported');
        if (error) throw Error(error.textContent);
        return queue.shift();
      };
    }, {controls, first, stride, count});
    const response = await page.goto(url.href);
    if (!response.ok()) throw Error(`Web build unavailable: ${response.status()}`);
    for (let i = 0; i < count; i++) {
      const frame = await page.waitForFunction(() => window.nextFrame(), null,
                                               {timeout: 180000});
      const png = Buffer.from(await frame.jsonValue(), 'base64');
      await frame.dispose();
      if (!process.stdout.write(png)) await once(process.stdout, 'drain');
    }
  } finally {
    await browser.close();
  }
}

record().catch(error => { console.error(error); process.exitCode = 1; });
