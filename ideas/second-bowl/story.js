'use strict';

const $ = selector => document.querySelector(selector);
const state = {};
const art = {
  hero: 'A hiker at a bend in a path to a red hut and a yellow ferry.',
  bend: 'Gold mushrooms on the left. A sauna ahead and a jetty to the right.',
  unlit: 'Cold stones, a ladle resting in the bucket and two pale logs behind the glass.',
  lit: 'A new fire warms the timber. The yellow ferry returns at dusk.',
  steam: 'A wooden ladle tips over black sauna stones. Steam rises in the lamplight.',
  bowl: 'Two enamel bowls on a plank table. One holds potatoes and chanterelles.',
  friend: 'An older man in a yellow oilskin shares supper with the hiker.',
  bed: 'At dusk, a hiker sleeps in a hammock between two birches by the shore.',
  winter: 'The hut in snow. A moped rests beside a stack of split birch.',
  play: 'The same bend with a flying motocross bike, a dog, a helicopter and a rocket.'
};

// Each action has the same outline everywhere it appears in the book.
const marks = {
  mushroom: 'M4 19C3 12 11 5 18 5s15 7 14 14c-6 3-22 3-28 0ZM15 21l-2 8q5 3 10 0l-2-8M10 15l2-3m8-1 1 1m4 3h1',
  flame: 'M19 3c1 9-9 10-7 17-2 0-5-3-5-5C1 25 11 32 18 32c13 0 15-13 9-19 0 3-2 4-3 5C26 12 24 7 19 3ZM14 31c-2-5 3-6 4-11 0 4 7 7 3 11',
  fish: 'M25 18Q14 5 3 18q11 13 22 0l7 6V12ZM10 17v1M12 11l5-4 3 6M13 13q6 5 0 10',
  door: 'M5 31h12M7 31V6h19v25h5M7 6l12-3v26L7 31m8-13v2M24 13q7 2 7-5',
  ladle: 'M4 15h15q-1 8-8 8t-7-8ZM19 15 31 5l2 3-14 9M9 29l1-2m6 4 1-3m6 0-1-3',
  bowl: 'M3 16h30q-2 12-15 12T3 16Zm10 12v2h10v-2M12 12c-5-4 5-5 0-9m6 9c-5-4 5-5 0-9m6 9c-5-4 5-5 0-9',
  ear: 'M9 17C4 2 28 1 28 14c0 6-7 8-8 12-1 8-10 7-10 0M14 16q-1-6 4-6c8 0 6 8 3 10M14 16q8 6 1 7',
  share: 'M4 24h5l5 4h12l7-7-2-2-7 4h-7m0 0h5q2-4-1-4h-6l-4-2-7 2zM9 8h19q-1 8-9 8T9 8Zm6-4h7',
  pack: 'M7 30V13q0-7 11-7t11 7v17ZM14 6V3h8v3M7 13h22M12 30v-9h12v9M15 13v3m6-3v3',
  bread: 'M8 28v-8C-1 11 9 6 15 8c5-6 15-2 16 4q1 4-3 7v10H8ZM13 13l1-4m6 3 2-6m3 17h-1m-9 1-1-1',
  ferry: 'M4 23 2 17h32l-5 7H5M8 17l3-7h14l4 7M14 10V6h6v4m-5 4h1m4 0h1M3 28q4 4 8 0 4 4 8 0 4 4 8 0 4 4 6 0',
  rest: 'M4 6v24M32 6v24M4 12q14 14 28 0-14 27-28 0ZM21 4a6 6 0 1 0 4 9q-8 1-4-9Z',
  boot: 'M6 4h13v11c0 5 12 4 12 11H5ZM5 30h26M16 10h4m-4 4h4m-2 4h4',
  wheel: 'M14 25a5 5 0 1 0-10 0 5 5 0 0 0 10 0Zm18 0a5 5 0 1 0-10 0 5 5 0 0 0 10 0ZM27 25l-5-16h-4M9 25l6-9h9l-6 9H9M6 14h9m8-2 5 1'
};

const clips = {};
function play(id) {
  const track = clips[id] ??= new Audio(id + '.m4a');
  track.currentTime = 0;
  track.play().catch(() => {
    $('#response').textContent += ' Sound unavailable in this browser.';
  });
}
function stop() {
  Object.values(clips).forEach(track => track.pause());
}
function action(icon, label, press, x, y, selected) {
  return { icon, label, press, x, y, selected };
}

const plates = [
  {
    key: 'arrival', image: 'hero', title: 'The second bowl',
    next: 'Walk down'
  },
  {
    key: 'fork', image: 'bend', title: 'You have an hour.',
    time: '18.12   /   At the fork', next: 'Step inside',
    prose: 'The last boat comes back at dusk. What catches your eye?',
    tip: 'Touch a picture. Try the same choices with the words off.',
    actions: [
      action('mushroom', 'Pick', () => {
        state.pick = true;
        return 'The cap is the colour of the light in the window. A handful fills your hat.';
      }, 15, 70, () => state.pick),
      action('flame', 'Look in', () => {
        state.kindling = true;
        return 'A box of matches. Newspaper folded under a neat stack of birch.';
      }, 50, 29, () => state.kindling),
      action('fish', 'Cast', () => {
        state.fish = true;
        return 'The float goes under beside the third post. Perch for supper.';
      }, 83, 34, () => state.fish)
    ],
    note: 'Let the bend do the pointing',
    detail: [
      'The yellow mushrooms catch the light that spills from the hut. The boards lead your eye to the boat. Before adding an icon, hide every marker and see where people walk.',
      'Hold the pointer over a thing or turn a stick towards it. Give the same action the same silhouette on a tree, in a wheel and in a pack. A little animation and a sound should tell you what happened even if you skip the words.'
    ]
  },
  {
    key: 'steam', image: 'steam', title: 'The first ladle.',
    time: '18.20   /   Wood-fired sauna', next: 'Find the pan',
    prose: 'Try the ladle while the stones are cold. Feed the stove, wait a breath, then listen to the difference.',
    tip: 'Sound on tap. A few minutes of heating pass in a moment here.',
    status: () => state.hot ? 'Hot stones' : 'Cold stones',
    actions: [
      action('flame', 'Feed the stove', () => {
        play('wood');
        state.poured = false;
        state.hot = true;
        return 'Two sticks of birch. The pipe ticks. By the time you come back, the room smells of warm wood.';
      }, null, null, () => state.hot),
      action('ladle', 'Pour', () => {
        play(state.hot ? 'hot' : 'cold');
        if (!state.hot) return 'A clink and a few drops on the floor. Try the fire.';
        const panel = $('#picture');
        panel.classList.remove('hiss');
        // Restart the plume even if the previous one is still fading.
        panel.getBoundingClientRect();
        panel.classList.add('hiss');
        state.poured = true;
        return 'The hiss fills the room. A moment later the heat finds the tips of your ears.';
      }),
      action('ear', 'Sit', () => {
        state.poured = false;
        play(state.hot ? 'room' : 'door');
        return state.hot ? 'The lake goes quiet behind the glass. The fire takes another breath.'
                         : 'The door clicks shut. The upper bench is still cold.';
      }),
      action('door', 'Air it out', () => {
        state.poured = false;
        play('door');
        return state.hot ? 'Cool air comes in around your ankles. The stones are still hot.'
                         : 'From here you can see the wake from the ferry.';
      })
    ],
    note: 'What takes a minute?',
    detail: [
      'The big window gives waiting a purpose. Lay the fire, take the bucket to the water, split tomorrow’s wood. You can sit on the high bench and watch the boat come back.',
      'This picture compares two pours using sound from the game prototype. In the simulation a log burns down to embers. Stones hold heat much longer than air. Open the door and the room cools quickly. Pour twice in a row and you hear the difference.',
      'The first test is simple. Can you tell from behind a closed door whether it’s worth going in?'
    ]
  },
  {
    key: 'supper', image: 'bowl', title: 'Enough for two.',
    time: '18.44   /   On the steps', next: 'Look up',
    prose: () => (state.fish ? 'Perch, potatoes and a good crust.' :
      state.pick ? 'Your hatful of chanterelles barely covered the pan.' :
      'There were potatoes and chanterelles in the pantry.') +
      ' A second bowl hangs from a nail. What goes in it?',
    tip: 'Leave a portion, eat it yourself or take it with you.',
    actions: [
      ...[
        ['share', 'Set a place', 'share', 'A spoon on the rim points towards the jetty.', 56, 38],
        ['bowl', 'Eat up', 'eat', 'You scrape up every crisp bit that stuck to the pan.', 43, 73],
        ['pack', 'Save for later', 'pack', 'You fold the last of it into a slice of rye for morning.', 16, 69]
      ].map(([icon, label, meal, line, x, y]) =>
        action(icon, label, () => {
          state.meal = meal;
          return line;
        }, x, y, () => state.meal === meal))
    ],
    note: 'A place for somebody',
    detail: [
      'Make sharing as easy as eating. A full bowl on a table can attract a passing neighbour. It could also be there when a second player comes ashore.',
      'The pot holds real portions. We can make supper necessary without making it fussy. Cook twice as much in the same pan. A packed meal buys you a morning on the road.'
    ]
  },
  {
    key: 'friend', image: 'friend', title: 'A pair of wet boots.',
    time: '18.51   /   The ferryman', next: 'Take a walk',
    prose: () => (state.meal === 'share' ?
      '“Is that for me?” You slide the bowl across.' :
      state.meal === 'pack' ?
      'He has stew in a flask. You find him a bowl. Your breakfast stays in the bag.' :
      'He has two portions of pea soup in a flask. He pours you a little anyway.') +
      ' The ferryman breaks a heel of rye in half.',
    tip: 'What would you like to hear about?',
    actions: [
      action('ferry', 'The crossing', () => {
        state.tale = 'boat';
        return '“When the water drops, look for the old road. It comes right out of the lake.”';
      }, null, null, () => state.tale === 'boat'),
      action('wheel', 'The moped', () => {
        state.tale = 'bike';
        return '“There’s one behind the woodpile. You’re welcome to it. Leave it at the next landing.”';
      }, null, null, () => state.tale === 'bike'),
      action('flame', 'The sauna', () => {
        state.tale = 'hut';
        return state.hot ? '“I saw the smoke from midstream. Thought I might get a little warmth.”'
                         : '“I’ll get the stove going. You mind the pan.”';
      }, null, null, () => state.tale === 'hut')
    ],
    note: 'The second author',
    detail: [
      'Give him a shift, a coat, an appetite and a way home. He comes ashore because the boat docks. He can be the one who feeds you.',
      'Walk on without meeting him and he still has an evening. The next time you pass, a wet print on the boards or an extra split of birch tells you someone has been here.'
    ]
  },
  {
    key: 'feel', image: 'bend', title: 'The hill is longer today.',
    time: 'A different evening   /   How it feels', next: 'Hang the hammock',
    prose: 'Try the walk after a missed meal and a short night. Bring back some colour with bread. Rest your eyes in the shade.',
    tip: 'Tap each symbol again to compare. The picture changes, the controls stay clear.',
    status: () => state.ate ? (state.slept ? 'Fed & rested' : 'Sleepy')
                           : (state.slept ? 'Hungry' : 'Hungry & sleepy'),
    actions: [
      action('bread', 'Have rye', () => {
        state.ate = !state.ate;
        return state.ate ? 'You catch the yellow of the mushrooms again.'
                         : 'Your stomach growls. Even the birches look pale.';
      }, null, null, () => state.ate),
      action('rest', 'Take a nap', () => {
        state.slept = !state.slept;
        return state.slept ? 'You can see the tops of the trees again.'
                          : 'It takes an effort to hold your eyes open.';
      }, null, null, () => state.slept)
    ],
    note: 'Let the body tell you',
    detail: [
      'Go far enough without eating and the climb becomes a walk. Your breath and empty stomach get louder. A meal lets you run uphill again. A brief nap lifts the heaviness for a while. A full night does more.',
      'Track effort, time awake, the local night and sleep missed over recent days. Count time in the world. Keep a little tiredness after one good night if the last few were short. Give the player time to enjoy a place before hunger asks again.',
      'Offer a still picture with sound and icons alone. Leave steering, text, menus and the horizon steady. No flashing. No chores while the game is closed.'
    ]
  },
  {
    key: 'bed', image: 'bed', title: 'One more crossing.',
    time: '21.37   /   Between the birches', next: 'Come back',
    prose: 'From the hammock you can see both lights. One stays still. The other moves slowly across the lake.',
    tip: 'The crossing takes nine minutes.',
    actions: [
      action('rest', 'Sleep', () => {
        state.watch = false;
        return 'At dawn the lamp is out. Someone has left your boots under the eaves.';
      }, null, null, () => state.watch === false),
      action('ferry', 'Stay up', () => {
        state.watch = true;
        return 'Halfway across, the ferryman blinks the light twice.';
      }, null, null, () => state.watch === true)
    ],
    note: 'Make waiting an action',
    detail: [
      'Let me pitch the hammock for the view. Show the real span between the two birches as I pick a second tree. When I lie down, settle the camera slowly into the cloth.',
      'Sleep moves the world on. The boat finishes its crossing and the stove cools. In company, a nap can run on shared time. Skip to morning when everyone lies down together.'
    ]
  },
  {
    key: 'winter', image: 'winter', title: 'Somebody washed it.',
    time: 'February   /   The same bend', next: 'Compare the starts',
    prose: () => (state.meal === 'share' ?
      'Your second bowl is upside down on the bench.' :
      'There’s a clean bowl on the bench. Someone has covered a loaf with it.') +
      (state.tale === 'bike' ? ' The moped is just where he said it would be.' :
        ' Fresh tracks turn in at the woodpile.'),
    tip: () => state.watch ? 'Two blinks from the doorway. You remember.' :
      'There’s time for a sauna before the next boat.',
    actions: [
      action('flame', 'Go inside', () => {
        play('door');
        return 'Your glasses fog. From the upper bench a familiar voice asks, “Hungry?”';
      }, 50, 42),
      action('wheel', 'Borrow it', () => {
        return 'A pair of mittens is tucked under the seat. The road follows the lake north.';
      }, 24, 59)
    ],
    note: 'A reason to return',
    detail: [
      'Keep the shape of the shore and the gap in the birches recognisable. Winter changes the way in. Now the tracks on the lake point to the other side.',
      'Store the small things people will look for. A clean bowl can tell a longer story than a counter that says how many suppers you cooked.'
    ]
  },
  {
    key: 'modes', image: 'hero', title: 'One shore, two starts.',
    time: 'Esc   /   A proposed choice', next: 'What comes first?',
    prose: () => state.play ?
      'Playground. The garage is open. The keys are in everything. Someone has already launched the shuttle.' :
      'Exploration. You arrive on foot with a pack. Later, someone might lend you a moped.',
    tip: 'Switch between the two pictures. This only changes the proposal.',
    actions: [
      action('boot', 'Exploration', () => {
        state.play = false;
        return 'The first thing you see is a light across the water.';
      }, null, null, () => !state.play),
      action('wheel', 'Playground', () => {
        state.play = true;
        return 'Every toy is here from the start. Race the dog to the lake.';
      }, null, null, () => state.play)
    ],
    note: 'Two ways into a familiar place',
    detail: [
      'Offer Exploration first in a new world. Start with the pack and a place to walk to. Leave the garage, computer room, vehicles and shortcuts in Playground. Keep the whole toy box available through Esc.',
      'Give each mode its own saved state on the same landscape. Keep existing games in Playground. Switch back to Exploration and the borrowed bike is still where you parked it.',
      'Test this with a family before changing the default. Can one person find something they care about on foot while another gets into the helicopter in seconds?'
    ]
  },
  {
    key: 'bets', image: 'winter', title: 'What comes first?', next: 'Cover'
  }
];
let current = 0;
const two = n => String(n).padStart(2, '0');
const value = entry => typeof entry === 'function' ? entry() : (entry ?? '');
function go(index) {
  location.hash = plates[index]?.key ?? 'arrival';
}

function place() {
  const box = $('#picture');
  const w = box.clientWidth, h = box.clientHeight;
  const scale = Math.max(w / 1728, h / 910);
  const fit = (size, span, f, length) =>
    Math.min(size - span / 2 - 5, Math.max(span / 2 + 5,
      size / 2 + scale * (f / 100 - .5) * length)) + 'px';
  for (const b of $('#spots').children) {
    b.style.setProperty('--x', fit(w, b.offsetWidth, b.dataset.x, 1728));
    b.style.setProperty('--y', fit(h, b.offsetHeight, b.dataset.y, 910));
  }
}

function update(reply) {
  const page = plates[current];
  const key = page.key;
  let image = page.image;
  if (key === 'modes' && state.play) image = 'play';
  if (key === 'steam' && !state.poured) {
    $('#picture').classList.remove('hiss');
    image = state.hot ? 'lit' : 'unlit';
  }
  if ($('#image').getAttribute('src') !== image + '.webp')
    $('#image').src = image + '.webp';
  $('#image').alt = art[image];
  $('#image').classList.toggle('spent', key === 'feel' && !state.ate);
  $('#image').classList.toggle('sleepy', key === 'feel' && !state.slept);
  $('#picture').classList.toggle('hot', key === 'steam' && !!state.hot);
  $('#weather').textContent = value(page.status);
  $('#prose').textContent = value(page.prose);
  $('#response').textContent = reply || value(page.tip);
  for (const b of document.querySelectorAll('.action')) {
    const choice = page.actions[b.dataset.index];
    if (choice.selected)
      b.setAttribute('aria-pressed', Boolean(choice.selected()));
  }
  place();
}

function show() {
  stop();
  current = Math.max(0, plates.findIndex(p => '#' + p.key === location.hash));
  const page = plates[current];
  const last = page.key === 'bets';
  document.title = (current ? page.title + ' · ' : '') + 'The second bowl · Moppe';
  document.documentElement.dataset.scene = page.key;
  $('.page').hidden = last;
  $('#bets').hidden = !last;
  $('#text').hidden = current === 0;
  $('#notes').hidden = !page.note;
  $('#back').disabled = current === 0;
  $('#counter').textContent = two(current + 1) + ' / ' + two(plates.length);
  $('#next span').textContent = page.next;
  $('#next').setAttribute('aria-label', page.next);
  $('#next').title = page.next;
  $('#when').textContent = value(page.time);
  $('#line').textContent = page.title;
  $('#spots').replaceChildren();
  $('#choices').replaceChildren();
  $('#picture').classList.remove('hiss');
  if (page.key === 'fork' || page.key === 'steam') {
    for (const key of ['unlit', 'lit']) new Image().src = key + '.webp';
  }
  for (const [i, choice] of (page.actions ?? []).entries()) {
    const b = document.createElement('button');
    b.className = 'action';
    b.setAttribute('aria-label', choice.label);
    b.title = choice.label;
    b.dataset.index = i;
    b.innerHTML = '<span class="medal"><svg viewBox="0 0 36 36" ' +
      'aria-hidden="true"><path d="' + marks[choice.icon] +
      '"/></svg></span><span class="label"></span>';
    b.querySelector('.label').textContent = choice.label;
    b.onclick = () => update(choice.press());
    if (choice.x != null) {
      b.dataset.x = choice.x;
      b.dataset.y = choice.y;
      $('#spots').append(b);
    } else $('#choices').append(b);
  }
  update();
  for (const link of document.querySelectorAll('#progress a, #index a')) {
    if (+link.dataset.index === current)
      link.setAttribute('aria-current', 'step');
    else link.removeAttribute('aria-current');
    link.classList.toggle('done', +link.dataset.index < current);
  }
  window.scrollTo(0, 0);
}

for (const [i, page] of plates.entries()) {
  const title = two(i + 1) + '  ' + page.title;
  const a = document.createElement('a');
  a.href = '#' + page.key;
  a.title = title;
  a.setAttribute('aria-label', title);
  a.dataset.index = i;
  $('#progress').append(a);
  const thumb = a.cloneNode();
  const img = new Image(380, 200);
  img.style.height = 'auto';
  img.alt = '';
  img.src = page.image + '.webp';
  thumb.append(img, title);
  thumb.onclick = () => $('#index').close();
  $('#index nav').append(thumb);
}

$('#contents').onclick = () => $('#index').showModal();
$('#notes').onclick = () => {
  const page = plates[current];
  $('#note-title').textContent = page.note;
  $('#explain').replaceChildren(...page.detail.map(line => {
    const p = document.createElement('p');
    p.textContent = line;
    return p;
  }));
  $('#note').showModal();
};
$('#speech').onclick = () => {
  const pictures = document.body.classList.toggle('pictures');
  $('#speech').setAttribute('aria-pressed', pictures);
  $('#speech span').textContent = pictures ? 'Show words' : 'Pictures only';
  place();
};
$('#restart').onclick = () => {
  for (const key of Object.keys(state)) delete state[key];
  if (document.body.classList.contains('pictures')) $('#speech').click();
  go(0);
};
$('#back').onclick = () => go(current - 1);
$('#next').onclick = () => go(current + 1);
$('#picture').onanimationend = () => $('#picture').classList.remove('hiss');
window.addEventListener('keydown', e => {
  if ($('dialog[open]') || e.altKey || e.ctrlKey || e.metaKey || e.shiftKey) return;
  if (e.key === 'ArrowRight') go(current + 1);
  else if (e.key === 'ArrowLeft') go(current - 1);
  else if (e.key === 'Escape') location.hash = 'modes';
  else return;
  e.preventDefault();
});
document.addEventListener('visibilitychange', () => {
  if (document.hidden) stop();
});
new ResizeObserver(place).observe($('#picture'));
document.fonts.ready.then(place);
window.addEventListener('hashchange', show);
show();
