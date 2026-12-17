// Render the live page one frame at a time, independent of GPU speed.
const {firefox} = require('playwright');
const {once} = require('node:events');
const {spawn} = require('node:child_process');

async function record(topic, output) {
  if (!topic || !output) throw new Error('Usage: node tools/record-wiki.cjs TOPIC OUT.mp4');
  const browser = await firefox.launch({headless: false, firefoxUserPrefs: {
    'dom.webgpu.enabled': true,
    'dom.webgpu.allow-in-parent': true,
    'gfx.webgpu.ignore-blocklist': true,
  }});
  try {
    const page = await browser.newPage();
    page.on('pageerror', console.error);
    await page.goto(`http://localhost:8080/reels/${topic}.html?record`);
    await page.waitForFunction(() => window.reel || window.reelError);
    const seconds = await page.evaluate(() => window.reel?.duration);
    if (!seconds) throw new Error(await page.evaluate(() => window.reelError));
    const fps = 30;
    const encoder = spawn('ffmpeg', ['-loglevel', 'error', '-y', '-f', 'image2pipe',
      '-framerate', fps, '-i', '-', '-c:v', 'libx264', '-crf', '17', '-pix_fmt',
      'yuv420p', '-movflags', '+faststart', output], {stdio: ['pipe', 'inherit', 'inherit']});
    const done = once(encoder, 'close');
    try {
      for (let i = 0; i < seconds * fps; ++i) {
        const data = await page.evaluate(time => {
          if (window.reelError) throw new Error(window.reelError);
          window.reel.show(time);
          return document.querySelector('.screen canvas').toDataURL('image/jpeg', .97).split(',')[1];
        }, i / fps);
        if (!encoder.stdin.write(Buffer.from(data, 'base64'))) await once(encoder.stdin, 'drain');
      }
    } finally {
      encoder.stdin.end();
    }
    const [code] = await done;
    if (code !== 0) throw new Error('ffmpeg failed');
  } finally {
    await browser.close();
  }
}

record(...process.argv.slice(2));
