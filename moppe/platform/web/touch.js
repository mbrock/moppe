// Runs in the page before the program starts (Emscripten's --pre-js),
// after pre.js.
//
// Adventure shares the mouse's pointer, including its menus and routes.
// In direct control (and for flying and swimming), a thumb
// put down on the left half finds a stick under it that walks and steers,
// and pushed well past its rim it runs; dragging on the right looks
// around; and the buttons are whatever the game says can be done just now
// (platform::offer_actions, from the HUD's prompts): what Space does under
// the right thumb (Jump, Boost, Brake, Flare, Begin), and the rest in
// words above it (Ride, Pick the chanterelle, Light a fire, Get off).
// They reach the game through the host's moppe_touch_* functions
// (moppe/platform/sdl/host.cc). The layout is shell.html's.

{
  const send = (name, ...values) => {
    const entry = Module['_moppe_touch_' + name];
    if (typeof entry === 'function')
      entry(...values);
  };

  // The notch and home bar, for the HUD (platform::safe_insets).
  const probe = document.createElement('div');
  probe.style.cssText =
    'position:fixed;visibility:hidden;pointer-events:none;' +
    'padding:env(safe-area-inset-top) env(safe-area-inset-right) ' +
    'env(safe-area-inset-bottom) env(safe-area-inset-left)';
  const measureInsets = () => {
    const style = getComputedStyle(probe);
    Module['moppeInsets'] =
      ['paddingLeft', 'paddingTop', 'paddingRight', 'paddingBottom']
        .map((side) => parseFloat(style[side]) || 0);
  };

  // A displacement past the dead zone, rescaled so the zone's edge reads
  // zero and full travel one.
  const axis = (displacement, deadZone, travel) => {
    const magnitude = Math.abs(displacement);
    if (magnitude <= deadZone)
      return 0;
    const value = Math.min(1, (magnitude - deadZone) / (travel - deadZone));
    return displacement < 0 ? -value : value;
  };

  const element = (className, parent, text) => {
    const made = document.createElement('div');
    made.className = className;
    if (text)
      made.textContent = text;
    parent.appendChild(made);
    return made;
  };

  // Game::TouchMode and PointerButton in platform.hh. Wait for lift to
  // click: starting a camera gesture must never replace a destination.
  const direct = 0, adventure = 1, dialog = 3, editor = 4;
  const primary = 0, orbit = 1, pan = 2;
  let mode = direct;
  const gestures = (controls) => {
    const slop = 10, holdMs = 350, minSpan = 32, zoomPerTick = .13;
    const row = 40, turnGain = 1.4;
    let last, held, timer, moved;
    const press = (button) => {
      held = button;
      send('button', held, 1, last.x, last.y);
    };
    const release = () => {
      clearTimeout(timer);
      if (held !== undefined)
        send('button', held, 0, last.x, last.y);
      held = last = undefined;
    };
    const point = ([a, b]) => {
      if (!b) return {x: a.clientX, y: a.clientY};
      return {
        x: (a.clientX + b.clientX) / 2,
        y: (a.clientY + b.clientY) / 2,
        span: Math.max(minSpan, Math.hypot(a.clientX - b.clientX,
                                           a.clientY - b.clientY)),
      };
    };
    const listen = (type, handle) => {
      addEventListener(type, (event) => {
        if (mode === direct || event.target.closest('.key, .how')) return;
        if (mode === editor && event.target !== Module['canvas']) return;
        event.preventDefault();
        // The first touch on a hybrid can still target SDL's canvas.
        event.stopPropagation();
        handle(event.touches);
      }, {capture: true, passive: false});
    };
    listen('touchstart', (touches) => {
      release();
      if (touches.length > 2) return;
      last = point(touches);
      moved = !!last.span;
      if (mode === editor) {
        if (!last.span) timer = setTimeout(() => press(orbit), 460);
        return;
      }
      if (mode !== adventure) return;
      if (last.span) press(pan);
      else timer = setTimeout(() => press(primary), holdMs);
    });
    listen('touchmove', (touches) => {
      if (!last) return;
      const next = point(touches);
      const dx = next.x - last.x, dy = next.y - last.y;
      if (!moved && Math.hypot(dx, dy) < (mode === editor ? 5 : slop)) return;
      clearTimeout(timer);
      moved = true;
      if (mode === dialog) {
        // Swipe through a list without activating the row under the finger.
        if (!last.span && Math.abs(dy) >= row) {
          send('scroll', last.x, last.y, Math.sign(dy));
          last = next;
        }
        return;
      }
      if (last.span && next.span !== last.span)
        send('scroll', next.x, next.y,
             Math.log(next.span / last.span) / zoomPerTick);
      if (held === undefined && mode === editor && !last.span)
        press(primary);
      if (held === undefined && !last.span)
        press(orbit);
      const gain = held === orbit && mode === adventure ? turnGain : 1;
      if (held !== undefined)
        send('look', next.x, next.y, gain * dx, gain * dy);
      last = next;
    });
    listen('touchend', () => {
      if (last && !moved && held === undefined) press(primary);
      // Ignore the remaining finger of a pinch until it lifts too.
      release();
    });
    listen('touchcancel', release);
    addEventListener('blur', release);
    Module['moppeTouchMode'] = (next) => {
      if (mode === next) return;
      release();
      mode = next;
      controls.dataset.mode =
        ['direct', 'adventure', 'chart', 'dialog', 'editor'][mode];
      controls.classList.remove('more');
    };
  };

  // Follows one finger from where it lands on `zone` until it lifts.
  const follow = (zone, began, moved, ended) => {
    let finger = null;
    zone.addEventListener('pointerdown', (event) => {
      if (event.pointerType === 'mouse' || finger !== null)
        return;
      event.preventDefault();
      finger = event.pointerId;
      zone.setPointerCapture(finger);
      began(event);
    });
    zone.addEventListener('pointermove', (event) => {
      if (event.pointerId === finger)
        moved(event);
    });
    const lift = (event) => {
      if (event.pointerId !== finger)
        return;
      finger = null;
      ended(event);
    };
    // An interrupted touch lets go like a lifted one, so nothing sticks.
    for (const type of ['pointerup', 'pointercancel', 'lostpointercapture'])
      zone.addEventListener(type, lift);
  };

  const build = () => {
    // SDL's window takes the body for the canvas alone and puts away what
    // else is in it, so the controls stand beside the body.
    const page = document.documentElement;
    const controls = element('', page);
    controls.id = 'touch';
    controls.hidden = true;
    gestures(controls);
    page.appendChild(probe);
    measureInsets();
    addEventListener('resize', measureInsets);
    addEventListener('orientationchange', measureInsets);

    // The stick: its base where the thumb landed, its knob under the thumb.
    const travel = 56, deadZone = 7, runAt = 1.5 * travel;
    const stickZone = element('zone stick', controls);
    const base = element('stick-base', controls);
    const knob = element('stick-knob', controls);
    let centre = { x: 0, y: 0 }, running = false;
    const place = (part, x, y) => {
      part.style.transform = `translate(${x}px, ${y}px)`;
    };
    const run = (wanted) => {
      if (wanted !== running)
        send('key', '^'.charCodeAt(0), wanted ? 1 : 0);
      running = wanted;
    };
    const push = (event) => {
      const dx = event.clientX - centre.x, dy = centre.y - event.clientY;
      const steer = axis(dx, deadZone, travel), turn = Math.abs(steer);
      // Small deflections steer finely, as on the iPhone.
      send('stick', Math.sign(steer) * turn * (0.35 + 0.65 * turn),
           axis(dy, deadZone, travel), 1);
      const length = Math.hypot(dx, dy);
      const scale = length > travel ? travel / length : 1;
      place(knob, centre.x + dx * scale, centre.y - dy * scale);
      // A dedicated Shift button owns skid, dive or descent. Full stick
      // must not press it, or release it under the other thumb.
      run(length > runAt && !offered.has('^'));
    };
    follow(stickZone,
      (event) => {
        centre = { x: event.clientX, y: event.clientY };
        place(base, centre.x, centre.y);
        base.classList.add('shown');
        knob.classList.add('shown');
        push(event);
      },
      push,
      () => {
        base.classList.remove('shown');
        knob.classList.remove('shown');
        run(false);
        send('stick', 0, 0, 0);
      });

    // Dragging on the right turns the head, as the mouse does.
    let last = { x: 0, y: 0 };
    follow(element('zone look', controls),
      (event) => { last = { x: event.clientX, y: event.clientY }; },
      (event) => {
        send('look', event.clientX, event.clientY,
             1.4 * (event.clientX - last.x), 1.4 * (event.clientY - last.y));
        last = { x: event.clientX, y: event.clientY };
      },
      () => {});

    // A button for a key, held while a finger is on it.
    const key = (className, parent, character) => {
      const button = element(className, parent);
      const code = character.charCodeAt(0);
      button.release = () => {
        if (button.classList.contains('held'))
          send('key', code, 0);
        button.classList.remove('held');
      };
      follow(button,
        () => { button.classList.add('held'); send('key', code, 1); },
        () => {},
        button.release);
      return button;
    };

    // What the game offers, a line each: the key's character code and the
    // words. Keep actions closest to Space, the travel and menu keys
    // above. A button survives a label change. When an offer ends,
    // release even a key whose finger is still down.
    const thumb = key('key thumb', controls, ' ');
    thumb.hidden = true;
    const offers = element('offers', controls);
    const tools = element('tools', controls);
    const shortcuts = new Set(['C', 'Q', '`', '\x1b']);
    const offered = new Map();
    Module['moppeOffers'] = (lines) => {
      const wanted = new Map();
      for (const line of lines.split('\n')) {
        const gap = line.indexOf(' ');
        if (gap > 0)
          wanted.set(String.fromCharCode(Number(line.slice(0, gap))),
                     line.slice(gap + 1));
      }
      if (wanted.has('^'))
        run(false);
      thumb.hidden = !wanted.has(' ');
      if (thumb.hidden)
        thumb.release();
      else
        thumb.textContent = wanted.get(' ');
      wanted.delete(' ');
      for (const [character, button] of offered)
        if (!wanted.has(character)) {
          button.release();
          button.remove();
          offered.delete(character);
        }
      let place = 0;
      for (const [character, words] of wanted) {
        if (!offered.has(character)) {
          const group = shortcuts.has(character) ? tools : offers;
          offered.set(character, key('key offer', group, character));
        }
        const button = offered.get(character);
        button.classList.toggle('back', character === '\x1b');
        button.classList.toggle('group', character === '\t');
        button.classList.toggle('phone', character === 'C');
        button.classList.toggle('scan', character === 'Q');
        button.textContent = words;
        button.style.order = character === 'Q' ? -1 : place++;
      }
    };
    const view = key('key view', tools, '\t');
    view.textContent = 'View';
    const more = element('key more', tools, '•••');
    more.addEventListener('click', () => controls.classList.toggle('more'));

    // Where the browser can fill the screen, a button asks it to, and to
    // hold the phone's screen sideways if it will. An iPhone's browser
    // cannot, but a page on its home screen opens without the browser's
    // bars, so there the button says how.
    const enter = page.requestFullscreen || page.webkitRequestFullscreen;
    const leave = document.exitFullscreen || document.webkitExitFullscreen;
    const filling = () =>
      document.fullscreenElement || document.webkitFullscreenElement;
    const alone = navigator.standalone ||
                  matchMedia('(display-mode: standalone)').matches ||
                  matchMedia('(display-mode: fullscreen)').matches;
    if ((document.fullscreenEnabled || document.webkitFullscreenEnabled) &&
        enter && leave) {
      const full = element('key full', tools, 'Full');
      full.addEventListener('click', () => {
        if (filling())
          leave.call(document);
        else
          Promise.resolve(enter.call(page, { navigationUI: 'hide' }))
            .then(() => screen.orientation.lock('landscape'))
            .catch(() => {});
      });
      for (const type of ['fullscreenchange', 'webkitfullscreenchange'])
        document.addEventListener(type, () => {
          full.textContent = filling() ? 'Exit' : 'Full';
        });
    } else if (!alone && navigator.standalone === false) {
      const full = element('key full', tools, 'Full');
      const how = element('how', controls,
        'For the whole screen: Share, then Add to Home Screen, ' +
        'and open Moppe from there.');
      how.hidden = true;
      full.addEventListener('click', () => { how.hidden = !how.hidden; });
      how.addEventListener('click', () => { how.hidden = true; });
    }

    for (const type of ['contextmenu', 'gesturestart', 'dblclick'])
      controls.addEventListener(type, (event) => event.preventDefault());
    // A mouse takes the page back for itself; the next finger returns them.
    // The game leaves its keyed prompts to the buttons while they show.
    const show = (shown) => {
      if (Module['moppeTouching'] === shown)
        return;
      controls.hidden = !shown;
      Module['moppeTouching'] = shown;
      send('active');
    };
    controls.addEventListener('pointermove', (event) => {
      if (event.pointerType === 'mouse')
        show(false);
    });
    addEventListener('touchstart', () => show(true),
                     { capture: true, passive: true });
    show(matchMedia('(pointer: coarse)').matches);
  };

  build();
}
