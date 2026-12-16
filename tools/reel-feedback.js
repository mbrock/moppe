import { VoicePace } from './mic.js';

const $ = id => document.getElementById(id);
const { fps, films, clips } = await (await fetch('edit')).json();
const wide = $('wide'), tall = $('tall'), seek = $('seek'), mode = $('mode');
const record = $('record'), device = $('device'), meter = $('meter');
const follow = $('follow'), suppress = $('suppress'), threshold = $('threshold');
const pace = new VoicePace();
// Keep settings for another pass in this tab. The random room URL and
// the audio itself never go into browser storage.
for (const el of [follow, suppress, threshold, $('delay'), $('quiet')]) {
  const key = 'moppe.' + el.id;
  const box = el.type === 'checkbox';
  try {
    const saved = sessionStorage.getItem(key);
    if (box && saved != null) el.checked = saved === 'true';
    else if (saved && (el === threshold ||
                       [...el.options].some(o => o.value === saved)))
      el.value = saved;
  } catch {} // Playback still works with storage disabled.
  el.addEventListener('change', () => {
    try { sessionStorage.setItem(key, box ? el.checked : el.value); }
    catch {}
  });
}
const rate = 48000;
let film, frame = 0, pendingSeek = false, running = false, animation;
let mic, pass, checking, stopping = false, endTimer, lastSound = .45;
let voiceHeld = false, speed = 1;
const second = t => Math.max(0, Math.floor(t));
const time = t => Math.floor(second(t) / 60) + ':' +
  String(second(t) % 60).padStart(2, '0');
const status = s => $('status').textContent = s;
function message(s = '') {
  $('message').textContent = s;
  $('message').hidden = !s;
}
function label(text) { record.querySelector('span').textContent = text; }

function show(n) {
  frame = Math.max(0, Math.min(film.frames - 1, n));
  seek.value = frame;
  seek.style.setProperty('--pct', frame * 100 / (film.frames - 1) + '%');
  $('position').textContent = time(wide.ended ? film.frames / fps : frame / fps);
  const i = film.shots.findLastIndex(([start]) => start <= frame);
  const [start, take, first, stride] = film.shots[i];
  $('source').textContent = clips ? 'Frame ' + frame :
    'Shot ' + String(i + 1).padStart(2, '0') + ' · ' + take;
  $('source').title = 'Source ' + ((first + (frame - start) * stride) / fps).toFixed(2) + 's';
}

function clock() {
  return Math.max(0, Math.round(mic.context.currentTime * rate) - pass.origin);
}

function log(action, n = frame, at) {
  if (pass?.origin == null || pass.closed) return;
  const e = { sample: at ?? clock(), cut: film.cut, mode: mode.value,
              frame: Math.max(0, Math.min(n, film.frames - 1)), action,
              playing: running && !pendingSeek };
  if (speed !== 1) e.speed = speed;
  if (voiceHeld) e.voice = true;
  pass.events.push(e);
  if (action === 'mark') {
    pass.marks.push(e);
    bookmarks();
  }
}

function bookmarks() {
  $('markers').replaceChildren();
  $('pins').replaceChildren();
  for (const e of pass?.marks || []) {
    if (e.cut !== film.cut) continue;
    const pin = document.createElement('i');
    pin.style.left = e.frame * 100 / (film.frames - 1) + '%';
    $('pins').append(pin);
    const button = document.createElement('button');
    button.textContent = '⚑ ' + time(e.frame / fps);
    button.onclick = () => { pause(); jump(e.frame); };
    $('markers').append(button);
  }
}

function playIcon() {
  $('play').setAttribute('aria-label', running ? 'Pause' : 'Play');
  $('play').innerHTML = '<svg viewBox="0 0 24 24"><path fill="currentColor" d="' +
    (running ? 'M6 5h4v14H6z M14 5h4v14h-4z' : 'M6 4l13 8-13 8z') + '"/></svg>';
}

function move() {
  if (!running) return;
  const t = wide.currentTime;
  if (!clips && !pendingSeek && Math.abs(tall.currentTime - t) > .085 && !tall.seeking)
    tall.currentTime = t;
  if (!pendingSeek) show(Math.floor(t * fps));
  animation = requestAnimationFrame(move);
}

function liveStatus() {
  if (!pass || pass.closed || stopping || wide.ended) return;
  status(voiceHeld ? 'Take your time · Resumes after a quiet beat' :
    !running ? 'Mic live · Space resumes the film' :
    follow.checked ? 'Listening for volume · Space takes over' :
    'Mic live · Space pauses only the film');
}

function setSpeed(value) {
  const next = Math.round(value * 100) / 100;
  if (speed === next) return;
  speed = next;
  // Both framings follow the same clock, including in Compare mode.
  // Pause via the transport rather than setting a zero playback rate.
  wide.playbackRate = tall.playbackRate = speed || 1;
  wide.volume = +$('volume').value * speed;
  $('speed').textContent = speed === 1 ? '' :
    speed === 0 ? 'Holding' : speed.toFixed(2) + '×';
}

function resetPace(override = false) {
  pace.reset(override);
  voiceHeld = false;
  setSpeed(1);
}

function pause(automatic = false) {
  if (!automatic) resetPace();
  cancelAnimationFrame(animation);
  wide.pause();
  tall.pause();
  running = false;
  playIcon();
  if (wide.readyState && !pendingSeek) show(Math.floor(wide.currentTime * fps));
  log('pause');
  liveStatus();
}

function jump(n) {
  clearTimeout(endTimer);
  resetPace();
  pendingSeek = true;
  show(n);
  wide.currentTime = (frame + .1) / fps;
  if (!clips) tall.currentTime = (frame + .1) / fps;
  log('seek');
  liveStatus();
}

async function play(automatic = false) {
  clearTimeout(endTimer);
  if (!automatic) resetPace(voiceHeld);
  if (!automatic && (wide.ended || frame === film.frames - 1)) jump(0);
  try {
    if (clips) await wide.play();
    else await Promise.all([wide.play(), tall.play()]);
    if (wide.paused) return;
    running = true;
    log('play');
    liveStatus();
    playIcon();
    cancelAnimationFrame(animation);
    move();
  } catch (e) {
    if (e.name !== 'AbortError') {
      pause();
      message('Playback stopped. Press Play to resume. ' + e.message);
    }
  }
}

// A manual pause, cut, seek or end always owns the transport. Pressing
// Play in a voice hold lets the rest of that thought run at full speed.
function listen(db, dt) {
  if (!follow.checked || stopping || wide.ended || pendingSeek ||
      (!running && !voiceHeld)) return;
  const next = pace.update(db, dt, +threshold.value, +$('delay').value,
                           +$('quiet').value);
  setSpeed(next);
  if (next === 0 && !voiceHeld) {
    voiceHeld = true;
    pause(true);
  } else if (next > 0 && voiceHeld) {
    voiceHeld = false;
    play(true);
  }
}
follow.onchange = () => {
  follow.blur();
  const resume = voiceHeld;
  resetPace();
  if (resume) play();
  if (!pass) status(follow.checked ?
    'Speak to slow the film · Space takes over · Mic only' :
    'Space pauses only the film · Mic only');
  else liveStatus();
};

function choose(item) {
  if (film === item) return;
  if (film) pause();
  clearTimeout(endTimer);
  pendingSeek = false;
  film = item;
  for (const el of $('titles').children)
    el.setAttribute('aria-pressed', el.dataset.cut === film.cut);
  wide.src = encodeURIComponent(film.wide);
  if (clips) {
    wide.setAttribute('aria-label', film.title);
    $('screen').classList.toggle('portrait', film.portrait);
  } else tall.src = encodeURIComponent(film.tall);
  seek.max = film.frames - 1;
  $('duration').textContent = ' / ' + time(film.frames / fps);
  show(0);
  log('cut');
  bookmarks();
  playIcon();
}

for (const item of films) {
  const button = document.createElement('button');
  button.textContent = item.title;
  button.dataset.cut = item.cut;
  const length = document.createElement('span');
  length.textContent = time(item.frames / fps);
  button.append(length);
  button.onclick = () => choose(item);
  $('titles').append(button);
}
wide.onseeked = () => {
  pendingSeek = false;
  log('picture', Math.floor(wide.currentTime * fps));
};
wide.onwaiting = () => { if (!pendingSeek) log('wait'); };
wide.onended = () => {
  pause();
  show(film.frames - 1);
  log('end');
  if (pass && !pass.closed) {
    status('Film over · Mic live for 30 more seconds. Finish now or replay.');
    endTimer = setTimeout(finish, 30000);
  }
};
// Record the frame presented, including dropped frames. In portrait the
// visible video is the clock for the replay, even on a slow decoder.
for (const video of [wide, tall]) {
  video.onerror = () => message('Could not load the movie. Check the local server.');
  function picture(_, metadata) {
    if (running && !pendingSeek && (mode.value === 'tall' ? video === tall : video === wide))
      log('picture', Math.round(metadata.mediaTime * fps));
    video.requestVideoFrameCallback(picture);
  }
  video.requestVideoFrameCallback?.(picture);
}
function framing() {
  $('screen').dataset.mode = mode.value;
  log('mode');
}
mode.onchange = () => { framing(); mode.blur(); };
if (clips) {
  mode.value = 'wide';
  mode.hidden = true;
} else if (matchMedia('(max-width: 720px)').matches) mode.value = 'tall';
framing();
choose(films[0]);
$('play').onclick = $('screen').onclick = () => running ? pause() : play();
$('back').onclick = () => jump(frame - fps * 5);
$('full').onclick = () => document.fullscreenElement ?
  document.exitFullscreen() : $('desk').requestFullscreen();
$('mark').onclick = () => log('mark');
seek.oninput = () => jump(+seek.value);
function volume(value) {
  if (value) lastSound = value;
  wide.volume = value * speed;
  $('volume').value = value;
  $('waves').style.opacity = value ? 1 : 0;
  $('sound').setAttribute('aria-label', value ? 'Mute film' : 'Unmute film');
}
$('volume').oninput = () => volume(+$('volume').value);
$('sound').onclick = () => volume(+$('volume').value ? 0 : lastSound);
volume(lastSound);

async function post(path, body) {
  const res = await fetch(path, { method: 'POST', headers: {
    'Content-Type': 'application/json' }, body: JSON.stringify(body) });
  if (!res.ok) throw Error('Local save failed (' + res.status + ')');
  return res.json();
}

function send(pcm, finish = false) {
  const p = pass;
  const chunk = {seq: p.seq++, offset: p.offset, events: p.events, finish};
  p.events = [];
  p.offset += pcm.length;
  p.backup.push(pcm);
  p.history.push(...chunk.events);
  const bytes = new Uint8Array(pcm.buffer);
  let raw = '';
  for (let i = 0; i < bytes.length; i += 8192)
    raw += String.fromCharCode(...bytes.subarray(i, i + 8192));
  chunk.audio = btoa(raw);
  p.writes = p.writes.then(async () => {
    for (let i = 0; i < 3; i++) {
      try { return await post(p.id, chunk); }
      catch (e) {
        if (i === 2) throw e;
        await new Promise(resolve => setTimeout(resolve, 300 * (i + 1)));
      }
    }
  });
  p.writes.catch(() => message('Local save interrupted. Finish to download a backup.'));
}

function fallback(p) {
  const header = new DataView(new ArrayBuffer(44));
  const tag = (n, s) => [...s].forEach((ch, i) => header.setUint8(n+i, ch.charCodeAt(0)));
  const u32 = (n, v) => header.setUint32(n, v, true);
  tag(0,'RIFF'); u32(4,36+2*p.offset); tag(8,'WAVEfmt '); u32(16,16);
  u32(20,65537); u32(24,rate); u32(28,rate*2); u32(32,16*65536+2);
  tag(36,'data'); u32(40,p.offset*2);
  for (const [id, name, data] of [
    ['listen', 'mic.wav', new Blob([header, ...p.backup], {type:'audio/wav'})],
    ['replay', 'events.jsonl', new Blob(p.history.map(e => JSON.stringify(e) + '\n'))]
  ]) {
    $(id).href = URL.createObjectURL(data);
    $(id).download = name;
    $(id).textContent = 'Download ' + name;
    $(id).hidden = false;
  }
  $('saved').hidden = false;
  message('Save both files before leaving this page. The local server lost connection.');
}

const percentFor = db => Math.max(0, Math.min(100, 100 + db * 100 / 60));
threshold.oninput = () => {
  $('db').textContent = threshold.value + ' dB';
  meter.style.setProperty('--gate', percentFor(+threshold.value) + '%');
};
threshold.oninput();
$('settings').ontoggle = () => {
  $('panel').hidden = !$('settings').open;
  $('settings').querySelector('summary').blur();
  if ($('settings').open) $('panel').scrollIntoView({block: 'nearest'});
};
for (const el of [$('delay'), $('quiet')]) el.onchange = () => el.blur();
function level(peak, db) {
  const percent = percentFor(db);
  meter.setAttribute('aria-valuenow', Math.round(percent));
  meter.firstElementChild.style.width = percent + '%';
  meter.firstElementChild.style.background = peak > .97 ? '#ff7261' :
    db >= +threshold.value ? '#9bdfb8' : '#a4b2ad';
}

function release() {
  clearTimeout(checking);
  const m = mic;
  mic = null;
  if (m) {
    m.stream.getTracks().forEach(track => track.stop());
    m.node?.disconnect();
    m.context.close();
  }
  meter.hidden = true;
  $('test').textContent = 'Check mic';
}

async function devices() {
  const selected = device.value;
  const inputs = await navigator.mediaDevices.enumerateDevices();
  const active = mic?.stream.getAudioTracks()[0]?.label;
  device.replaceChildren(new Option(!selected && active ? active : 'Default microphone', ''));
  for (const input of inputs)
    if (input.kind === 'audioinput' && input.label && input.deviceId &&
        input.deviceId !== 'default')
      device.add(new Option(input.label, input.deviceId));
  if ([...device.options].some(o => o.value === selected)) device.value = selected;
}

function controls(busy) {
  record.disabled = busy;
  $('test').disabled = device.disabled = suppress.disabled = busy || !!pass;
}

async function openMic() {
  if (mic) return;
  const context = new AudioContext({ sampleRate: rate });
  let stream;
  try {
    await context.resume();
    stream = await navigator.mediaDevices.getUserMedia({video: false, audio: {
      deviceId: device.value ? {exact:device.value} : undefined,
      channelCount: 1, echoCancellation: true, autoGainControl: false,
      noiseSuppression: suppress.checked
    }});
    await context.audioWorklet.addModule('mic.js');
    const node = new AudioWorkletNode(context, 'commentary', {
      channelCount: 1, channelCountMode: 'explicit'
    });
    const input = context.createMediaStreamSource(stream);
    input.connect(node).connect(context.destination);
    mic = {stream, context, node, input};
    stream.getAudioTracks()[0].onended = () => {
      if (pass) finish(); else stopCheck();
      message('The microphone disconnected.');
    };
    meter.hidden = false;
    await devices();
    node.port.onmessage = ({ data }) => {
      if (mic?.node !== node) return;
      if (data.peak != null) {
        level(data.peak, data.db);
        if (pass?.origin != null && !pass.closed) {
          listen(data.db, data.dt);
          $('elapsed').textContent = time(clock() / rate);
          if (data.peak > .004) pass.lastSignal = clock();
          if (clock() - pass.lastSignal > rate * 8 && !$('message').textContent)
            message('Very quiet input. Check your mic level or the selected device.');
          if (data.peak > .004 && $('message').textContent.startsWith('Very quiet')) message();
        }
      } else if (data.origin != null) {
        pass.origin = data.origin;
        log('start', frame, 0);
        pass.started();
      } else if (data.pcm) {
        if (!pass.closed) send(data.pcm);
      } else if (data.stopped) pass.stopped();
    };
  } catch (e) {
    stream?.getTracks().forEach(track => track.stop());
    context.close();
    mic = null;
    throw e;
  }
}

function stopCheck() {
  release();
  status('Mic off · Check complete. Record & play starts a new pass.');
}
function failed(e) {
  release();
  pass = null;
  message(e.name === 'NotAllowedError' ?
    'Allow microphone access in the browser and macOS Privacy & Security, then try again.' :
    'Could not start recording. ' + e.message);
  status('Mic off · You can still watch the film.');
  controls(false);
}
async function checkMic() {
  controls(true);
  message();
  try {
    await openMic();
    $('test').textContent = 'Stop check';
  status('Level check · Speak above the white mark · No audio saved');
    checking = setTimeout(stopCheck, 15000);
  } catch (e) { failed(e); }
  controls(false);
}
$('test').onclick = () => mic ? stopCheck() : checkMic();
device.onchange = () => {
  device.blur();
  if (mic) { stopCheck(); checkMic(); }
};
suppress.onchange = () => {
  suppress.blur();
  if (mic) { stopCheck(); checkMic(); }
};

async function start() {
  controls(true);
  message();
  clearTimeout(checking);
  status('Waiting for microphone access…');
  try {
    await openMic();
    const review = await post('start', {});
    pass = {id:review.id, seq:0, offset:0, backup:[], history:[], events:[],
            marks:[], lastSignal:0, writes:Promise.resolve()};
    const ready = new Promise(resolve => pass.started = resolve);
    mic.node.port.postMessage('start');
    await ready;
    $('badge').hidden = $('mark').hidden = false;
    $('test').hidden = true;
    record.classList.add('live');
    label('Finish & save');
    liveStatus();
    controls(false);
    // A timeupdate can trail a frame callback. Don't put the playhead
    // back one frame every quarter second in the recorded timeline.
    if (!wide.requestVideoFrameCallback)
      pass.timer = setInterval(() => log('tick'), 67);
    pass.limit = setTimeout(finish, 30 * 60 * 1000);
    if (!running) await play();
  } catch (e) { failed(e); }
}

async function result(state) {
  $('listen').href = pass.id + '/mic.wav';
  $('trackName').textContent = pass.id;
  $('saved').hidden = false;
  while (state.state === 'rendering') {
    status('Mic saved · Building your replay…');
    await new Promise(resolve => setTimeout(resolve, 1000));
    const reply = await fetch(pass.id + '/status');
    if (!reply.ok) throw Error();
    state = await reply.json();
  }
  if (state.state === 'ready') {
    $('replay').href = pass.id + '/replay.mp4';
    $('replay').hidden = false;
    status('Saved on this Mac · Ready for review.');
  } else message(state.message);
}

async function finish() {
  if (stopping || !pass || pass.closed) return;
  stopping = true;
  clearTimeout(endTimer);
  clearTimeout(pass.limit);
  clearInterval(pass.timer);
  controls(true);
  pause();
  log('finish');
  const done = new Promise(resolve => pass.stopped = resolve);
  mic.node.port.postMessage('stop');
  await Promise.race([done, new Promise(resolve => setTimeout(resolve, 1000))]);
  pass.closed = true;
  release();
  $('settings').open = false;
  $('panel').hidden = true;
  $('badge').hidden = $('mark').hidden = record.hidden = $('inputs').hidden = true;
  status('Mic off · Saving…');
  send(new Int16Array(0), true);
  try {
    const state = await pass.writes;
    if (state.samples !== pass.offset) throw Error();
    pass.saved = true;
    pass.backup = [];
    await result(state);
  } catch {
    if (!pass.saved) fallback(pass);
    else status('Mic saved · Open the local folder for your replay.');
  }
}
record.onclick = () => pass ? finish() : start();
$('again').onclick = () => location.reload();
window.addEventListener('beforeunload', e => {
  if (pass && !pass.saved) { e.preventDefault(); e.returnValue = true; }
});
window.addEventListener('pagehide', release);
document.onkeydown = e => {
  if (e.altKey || e.ctrlKey || e.metaKey || e.target.tagName === 'SELECT') return;
  const key = e.key.toLowerCase();
  if (key.startsWith('arrow') && e.target === threshold) return;
  if (key === ' ' && (e.target.type === 'checkbox' ||
                      e.target.tagName === 'SUMMARY')) return;
  if (key === ' ') { e.preventDefault(); if (!e.repeat) $('play').click(); }
  if (key === 'm' && !e.repeat && pass && !pass.closed) log('mark');
  if (key === 'j' || key === 'l') jump(frame + (key === 'j' ? -5 : 5) * fps);
  if (key === 'f' && !e.repeat) $('full').click();
  if (key === 'arrowleft' || key === 'arrowright') {
    e.preventDefault();
    pause();
    jump(frame + (key === 'arrowleft' ? -1 : 1));
  }
};
if (navigator.mediaDevices && window.AudioWorkletNode) {
  devices().catch(() => {});
  controls(false);
} else {
  controls(true);
  message('Use this local URL in Chrome to enable microphone recording.');
}
