'use strict';

const $ = selector => document.querySelector(selector);
const el = (tag, cls, text) => {
  const node = document.createElement(tag);
  if (cls) node.className = cls;
  if (text != null) node.textContent = text;
  return node;
};

function write(node, value) {
  const text = String(value ?? '');
  if (node.textContent !== text) node.textContent = text;
}

function icon(id) {
  const ns = 'http://www.w3.org/2000/svg';
  const svg = document.createElementNS(ns, 'svg');
  svg.setAttribute('aria-hidden', 'true');
  const use = document.createElementNS(ns, 'use');
  use.setAttribute('href', '#' + id);
  svg.append(use);
  return svg;
}

function link(title, href) {
  if (!href || !href.startsWith('https://')) return el('span', '', title);
  const a = el('a', '', title + ' ');
  a.href = href;
  a.target = '_blank';
  a.rel = 'noopener noreferrer';
  a.append(icon('out'));
  return a;
}

function stamp(node, date, prefix = '', seconds = false) {
  const d = new Date(date);
  if (!date || isNaN(d)) return write(node, '');
  const now = new Date();
  const time = d.toLocaleTimeString([], {
    hour: '2-digit', minute: '2-digit',
    second: seconds ? '2-digit' : undefined, hour12: false
  });
  const day = now.toDateString() === d.toDateString() ? '' :
    d.toLocaleDateString([], { day: 'numeric', month: 'short' }) + ' · ';
  node.dateTime = date;
  node.title = d.toLocaleString();
  write(node, prefix + day + time);
}

// Patch a row only when its data changes. Inserting a thread or a new photo
// at the front must leave every existing link and button in place.
function rows(list, items, key, build) {
  const old = new Map(Array.from(list.children, n => [n.dataset.key, n]));
  let cursor = list.firstElementChild;
  for (const [i, item] of items.entries()) {
    const id = String(key(item, i));
    const signature = JSON.stringify(item);
    let node = old.get(id);
    old.delete(id);
    if (!node || node.dataset.signature !== signature) {
      const replacement = build(item);
      replacement.dataset.key = id;
      replacement.dataset.signature = signature;
      if (node) {
        const active = node.contains(document.activeElement);
        if (cursor === node) cursor = replacement;
        node.replaceWith(replacement);
        if (active) {
          (replacement.querySelector('a') ?? replacement)
            .focus({preventScroll: true});
        }
      }
      node = replacement;
    }
    if (node !== cursor) {
      const active = document.activeElement;
      list.insertBefore(node, cursor);
      if (node.contains(active)) active.focus({preventScroll: true});
    }
    cursor = node.nextElementSibling;
  }
  for (const node of old.values()) node.remove();
}

function person(p) {
  const row = el('li');
  const who = el('div', 'line person');
  const state = el('span', 'state ' + p.state, {
    active: 'Active', done: 'Done', checking: 'Checking', waiting: 'Waiting'
  }[p.state] || p.state);
  if (p.state === 'done') state.prepend(icon('tick'));
  who.append(el('strong', '', p.name), el('span', 'role', p.role), state);
  row.append(who, el('p', '', p.task));
  return row;
}

function change(item) {
  const row = el('li');
  row.append(el('strong', '', item.title));
  if (item.commit) row.append(el('code', '', item.commit));
  row.append(el('p', '', item.detail));
  return row;
}

function check(item) {
  const row = el('li');
  const symbols = {pass: 'tick', checking: 'watch', warn: 'warn'};
  const badge = icon(symbols[item.state]);
  badge.classList.add(item.state);
  const label = [item.label, item.state, item.value].join(', ');
  row.setAttribute('aria-label', label);
  row.append(badge, el('span', '', item.label), el('span', '', item.value));
  return row;
}

function thread(item) {
  const row = el('li');
  const date = el('time');
  stamp(date, item.updated);
  row.append(link(item.title, item.href), date);
  return row;
}

function commit(c) {
  const row = el('li');
  const meta = el('div', 'line');
  const date = el('time');
  stamp(date, c.time);
  if (c.incoming) meta.append(el('span', 'incoming', 'Incoming'));
  meta.append(el('span', '', c.source), el('code', '', c.id), date);
  row.append(link(c.subject, c.href), meta);
  return row;
}

function temple(report) {
  $('#temple').hidden = !report || report.status === 'Disabled';
  if ($('#temple').hidden) return;
  const {tracked, areas, checked, status, commits} = report;
  stamp($('#temple-time'), checked, 'Checked ');
  const offline = status === 'Unavailable';
  const prefix = offline ? 'Last check · ' : '';
  const count = tracked === 1 ? 'One file changed' : tracked + ' files changed';
  write($('#temple-status'), offline ? 'Temple unavailable' :
    tracked == null ? 'Connecting' : tracked ? count : 'No pending edits');
  write($('#temple-detail'), tracked == null ? '' : prefix +
    (areas?.length ? areas.join(' · ') :
     tracked ? 'Work in the Moppe checkout.' : 'Latest published changes'));
  rows($('#temple-visits'), commits ?? [], c => c.id, commit);
}

function repository(git, amp) {
  $('.branch').hidden = !git.branch;
  write($('#branch-name'), git.branch);
  write($('#ref'), git.branch);
  write($('#head'), git.head);
  stamp($('#read-at'), git.checked, 'Checked ', true);
  const sync = $('#sync');
  sync.classList.toggle('warn', !!git.offline);
  const {ahead, behind} = git;
  write(sync, git.offline ? 'Upstream unavailable · last known state' :
    ahead == null ? 'No upstream comparison' :
    ahead || behind ? ahead + ' ahead · ' + behind + ' behind' :
    'Up to date with upstream');
  const commits = git.commits ?? [];
  rows($('#history'), commits, c => c.id, commit);
  $('#repository details').hidden = !commits.length;
  write($('#amp-status'), amp.status);
  write($('#amp-detail'), amp.detail);
  const incoming = commits.filter(c => c.incoming && c.source === 'Amp');
  rows($('#incoming'), incoming, c => c.id, commit);
  rows($('#threads'), amp.threads ?? [], t => t.href || t.title, thread);
}

const gallery = $('#gallery');
const strip = $('#strip');
const stage = $('#media');
const expand = $('.expand');
let library = [];
let filter = 'all';
let captures = [];
let current;
let engaged = false;
const chapters = $('#chapters');
const cuts = $('#cuts');

function otherCut(item) {
  if (!item.pair || item.kind !== 'video') return;
  return captures.find(c => c.kind === 'video' && c.pair === item.pair &&
    !!c.portrait !== !!item.portrait);
}

for (const button of cuts.children) {
  button.onclick = () => {
    const next = otherCut(current);
    if (!next || !!next.portrait !== (button.value === 'tall')) return;
    select(next.id);
  };
}
const featured = new URLSearchParams(location.search).get('watch');

function thumbnail(item) {
  const button = el('button');
  const video = item.kind === 'video';
  const format = item.pair ?
    (item.portrait ? ' · Portrait' : ' · Landscape') : '';
  const label = (video ? 'Film · ' : 'Still · ') + item.title + format;
  button.type = 'button';
  button.setAttribute('aria-label', label);
  button.title = label;
  const src = video ? item.poster : item.src;
  if (src) {
    const img = el('img');
    img.alt = '';
    img.src = src;
    button.append(img);
  }
  if (video) button.append(icon('play'));
  button.onclick = () => select(item.id);
  return button;
}

function mount(item) {
  const previous = stage.querySelector('video');
  // Paired prints share an edit clock. Carry it across only when the
  // viewer has started this film. Browsing unrelated films starts fresh.
  const resume = previous?.controls && !previous.ended &&
    current.pair && current.pair === item.pair;
  const playing = resume && !previous.paused;
  previous?.pause();
  stage.parentElement.classList.toggle('tall', !!item.portrait);
  chapters.hidden = true;
  chapters.replaceChildren();
  if (item.kind === 'image') {
    const img = el('img');
    img.src = item.src;
    img.alt = item.title;
    img.onclick = toggleView;
    stage.replaceChildren(img);
    return;
  }
  const video = el('video');
  video.preload = item.poster ? 'none' : 'metadata';
  video.playsInline = true;
  video.loop = item.loop === true;
  video.setAttribute('aria-label', item.title);
  if (item.poster) video.poster = item.poster;
  const start = el('button', 'start');
  start.type = 'button';
  start.setAttribute('aria-label', 'Play ' + item.title);
  start.append(icon('play'));
  function play() {
    engaged = true;
    video.controls = true;
    const focused = document.activeElement === start;
    start.hidden = true;
    if (focused) video.focus({preventScroll: true});
    video.play().catch(() => {
      if (stage.contains(video) && !video.error) {
        start.hidden = false;
        video.controls = false;
      }
    });
  }
  start.onclick = play;
  video.addEventListener('click', () => {
    if (!video.controls) play();
  }, {once: true});
  // Chapters belong to the mounted video. The live feed may refresh
  // or put another story first while somebody is reviewing a gesture.
  const scenes = (item.chapters || []).filter(c =>
    Number.isFinite(c.at) && c.at >= 0 && c.title).sort((a, b) => a.at - b.at);
  if (scenes.length) {
    chapters.hidden = false;
    const links = scenes.map(({at, title}) => {
      const button = el('button');
      button.type = 'button';
      const seconds = String(Math.floor(at % 60)).padStart(2, '0');
      button.append(el('span', '', Math.floor(at / 60) + ':' + seconds), title);
      button.onclick = () => {
        video.currentTime = at;
        play();
      };
      chapters.append(button);
      return button;
    });
    let selected;
    const mark = () => {
      const next = links[scenes.findLastIndex(c => c.at <= video.currentTime)];
      if (next === selected) return;
      selected?.removeAttribute('aria-current');
      next?.setAttribute('aria-current', 'time');
      selected = next;
    };
    video.addEventListener('timeupdate', mark);
    mark();
  }
  video.onerror = () => {
    if (stage.contains(video)) {
      chapters.hidden = true;
      stage.replaceChildren(el('p', '', 'This clip could not be played.'));
    }
  };
  video.src = item.src;
  stage.replaceChildren(video, start);
  if (resume) {
    video.preload = 'auto';
    video.muted = previous.muted;
    video.volume = previous.volume;
    video.playbackRate = previous.playbackRate;
    video.currentTime = previous.currentTime;
    video.controls = true;
    start.hidden = true;
    if (playing) play();
  }
}

function select(id, manual = true) {
  const i = captures.findIndex(item => item.id === id);
  if (i < 0) return;
  if (manual) engaged = true;
  const item = captures[i];
  if (current?.id !== id || (!engaged && current.src !== item.src)) {
    mount(item);
  }
  if (engaged && current?.id !== id) {
    // Shared screening links should reopen whichever version is in view.
    const url = new URL(location.href);
    if (url.searchParams.has('watch')) {
      url.searchParams.set('watch', id);
      history.replaceState(null, '', url);
    }
  }
  current = item;
  cuts.hidden = !otherCut(item);
  for (const button of cuts.children)
    button.setAttribute('aria-pressed',
      String((button.value === 'tall') === !!item.portrait));
  const save = $('#save-film');
  save.hidden = !/^\/media\/[\w-]+\.mp4$/.test(item.small?.src);
  if (!save.hidden) {
    const format = item.portrait ? 'Portrait' : 'Landscape';
    save.href = item.small.src;
    save.download = item.title + ' - ' + format + '.mp4';
    save.title = 'Download ' + save.download;
    save.setAttribute('aria-label', save.title);
    write(save.querySelector('span'), item.small.size);
  }
  write($('#media-title'), item.title);
  write($('#caption'), item.caption);
  write($('#position'), (i + 1) + ' / ' + captures.length);
  for (const [j, button] of Array.from(strip.children).entries()) {
    if (j === i) button.setAttribute('aria-current', 'true');
    else button.removeAttribute('aria-current');
  }
  if (manual) {
    const box = strip.getBoundingClientRect();
    const thumb = strip.children[i].getBoundingClientRect();
    const left = thumb.left - box.left - 4;
    const right = thumb.right - box.right + 4;
    strip.scrollLeft += Math.min(0, left) + Math.max(0, right);
  }
}

function step(offset) {
  const i = captures.indexOf(current);
  select(captures[(i + offset + captures.length) % captures.length].id);
}
$('#prev').onclick = () => step(-1);
$('#next').onclick = () => step(1);

const picks = document.querySelectorAll('.picks button');
for (const pick of picks) {
  pick.onclick = () => {
    if (filter === pick.value) return;
    filter = pick.value;
    engaged = true;
    exhibit(library, true);
    strip.scrollLeft = 0;
  };
}

function exhibit(media, changed = false) {
  library = media;
  const kind = item => item.art ? 'art' : item.kind;
  const count = value => value === 'all' ? media.length :
    media.filter(item => kind(item) === value).length;
  if (!count(filter)) filter = 'all';
  for (const pick of picks) {
    pick.hidden = !count(pick.value);
    pick.setAttribute('aria-pressed', String(filter === pick.value));
  }
  // A new featured film must never cut into something already being watched.
  const focused = gallery.contains(document.activeElement);
  const keep = current && !changed && (engaged || focused);
  captures = media.filter(item => filter === 'all' || kind(item) === filter);
  if (keep && !captures.some(c => c.id === current.id)) captures.push(current);
  gallery.hidden = !captures.length;
  if (gallery.hidden) return;
  strip.hidden = $('.controls').hidden = captures.length < 2;
  rows(strip, captures, c => c.id, thumbnail);
  const opening = !current && captures.find(c => c.id === featured);
  select(keep ? current.id : opening ? opening.id : captures[0].id, false);
  if (opening) toggleView();
}

function toggleView() {
  const large = document.body.classList.toggle('viewing');
  engaged = true;
  for (const background of document.querySelectorAll(
    '.mast, .rail, .story > section:not(#gallery), footer')) {
    background.inert = large;
  }
  if (large) {
    gallery.setAttribute('role', 'dialog');
    gallery.setAttribute('aria-modal', 'true');
  } else {
    gallery.removeAttribute('role');
    gallery.removeAttribute('aria-modal');
  }
  expand.title = large ? 'Close viewer' : 'Enlarge viewer';
  expand.setAttribute('aria-label', expand.title);
  expand.replaceChildren(icon(large ? 'close' : 'expand'));
  expand.focus({preventScroll: true});
}
expand.onclick = toggleView;
gallery.addEventListener('keydown', e => {
  if (e.key === 'Escape' && document.body.classList.contains('viewing')) {
    toggleView();
  }
  if (e.target.tagName === 'VIDEO') return;
  if (e.altKey || e.ctrlKey || e.metaKey) return;
  if (e.key === 'ArrowRight' || e.key === 'ArrowLeft') {
    e.preventDefault();
    if (chapters.contains(e.target) || cuts.contains(e.target)) {
      const sibling = e.key === 'ArrowRight' ? e.target.nextElementSibling :
        e.target.previousElementSibling;
      sibling?.focus();
      return;
    }
    step(e.key === 'ArrowRight' ? 1 : -1);
    if (strip.contains(e.target)) {
      strip.children[captures.indexOf(current)].focus();
    }
  }
});

function render(data) {
  write($('#headline'), data.headline || 'Moppe');
  write($('#now'), data.now);
  write($('#web-build'), data.published?.web ?? '');
  write($('#desktop-build'), data.published?.desktop ?? '');
  stamp($('#updated'), data.updated, 'Updated ');
  write($('#goal'), data.goal);
  $('#goal-title').hidden = !data.goal;
  $('#next-title').hidden = !data.next?.length;
  $('#plan').hidden = !data.goal && !data.next?.length;
  $('#team').hidden = !data.people?.length;
  $('#work').hidden = !data.recent?.length;
  $('#validation').hidden = !data.checks?.length;
  rows($('#people'), data.people ?? [], p => p.name, person);
  rows($('#recent'), data.recent ?? [], c => c.title, change);
  rows($('#upcoming'), data.next ?? [], (_, i) => i, s => el('li', '', s));
  rows($('#checks'), data.checks ?? [], t => t.label, check);
  repository(data.git ?? {}, data.amp ?? {});
  temple(data.temple);
  exhibit(data.media ?? []);
  $('main').setAttribute('aria-busy', 'false');
}

let fetching = false;
async function refresh() {
  if (fetching) return;
  fetching = true;
  const signal = $('#signal');
  const controller = new AbortController();
  const timeout = setTimeout(() => controller.abort(), 9000);
  try {
    const res = await fetch('/state.json', {
      cache: 'no-store', signal: controller.signal
    });
    if (!res.ok) throw new Error(res.statusText);
    render(await res.json());
    signal.className = 'live';
    write(signal, 'Live');
  } catch (error) {
    signal.className = 'stale';
    write(signal, 'Reconnecting');
    if ($('main').getAttribute('aria-busy') === 'true') {
      write($('#headline'), 'Waiting for the field notes');
      write($('#now'), 'The station will try again in a few seconds.');
    }
    console.warn('Field station update unavailable', error);
  } finally {
    clearTimeout(timeout);
    fetching = false;
  }
}
refresh();
setInterval(refresh, 4000);
document.addEventListener('visibilitychange', () => {
  if (!document.hidden) refresh();
});
