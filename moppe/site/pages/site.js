const lighting = document.querySelector('#cinematic');
if (lighting) {
  const play = document.querySelector('.hero .play');
  const normal = play.href;
  const cinematic = new URL(normal);
  cinematic.searchParams.set('args', '--graphics-quality cinematic');
  function chooseLighting() {
    play.href = lighting.checked ? cinematic.href : normal;
  }
  lighting.addEventListener('change', chooseLighting);
  window.addEventListener('pageshow', chooseLighting);
  lighting.closest('label').hidden = false;
  chooseLighting();
}

const trailer = document.querySelector('dialog');
if (trailer) {
  const video = trailer.querySelector('video');
  document.querySelector('#watch').onclick = () => {
    trailer.showModal();
    video.play().catch(error => {
      // Closing the dialog can pause playback before the trailer loads.
      if (error.name !== 'AbortError') console.error(error);
    });
  };
  trailer.onclose = () => video.pause();
  trailer.onclick = event => {
    if (event.target === trailer) trailer.close();
  };

  const strip = document.querySelector('.strip');
  const [prev, next] = document.querySelectorAll('#screenshots button');
  function arrows() {
    prev.disabled = strip.scrollLeft < 1;
    next.disabled = strip.scrollWidth - strip.clientWidth - strip.scrollLeft < 1;
  }
  strip.onscroll = arrows;
  new ResizeObserver(arrows).observe(strip);
  prev.onclick = () => strip.scrollBy(-strip.clientWidth, 0);
  next.onclick = () => strip.scrollBy(strip.clientWidth, 0);
}

const search = document.querySelector('.library input');
if (search) {
  function filter() {
    const query = search.value.toLowerCase().trim();
    for (const link of document.querySelectorAll('.library nav a')) {
      const section = document.querySelector(link.hash);
      for (const row of section.querySelectorAll('a')) {
        row.hidden = !row.textContent.toLowerCase().includes(query);
      }
      link.hidden = section.hidden = !section.querySelector('a:not([hidden])');
    }
    document.querySelector('.library p').hidden = !!document.querySelector('section:not([hidden])');
  }
  search.oninput = filter;
  window.onpageshow = filter;
}

const vistas = document.querySelector('.vistas');
if (vistas) {
  const hero = document.querySelector('.hero');
  const scenes = [
    ['', 'Sunrise on the river'],
    ['snowline', 'Above the snowline'],
    ['wake', 'Out on the lake'],
    ['headlights', 'The road home'],
  ];
  let index = 0;
  function showScene(step) {
    index = (index + step + scenes.length) % scenes.length;
    const [name, caption] = scenes[index];
    const image = name && document.querySelector(`.strip img[src$="/${name}.jpg"]`);
    hero.style.setProperty('--vista', image ? `url("${image.src}")` : '');
    vistas.querySelector('span').textContent = caption;
  }
  const [back, forward] = vistas.querySelectorAll('button');
  back.onclick = () => showScene(-1);
  forward.onclick = () => showScene(1);
  vistas.hidden = false;

  const picker = document.querySelector('.picker');
  const model = document.querySelector('.rides img');
  const tips = document.querySelectorAll('.tips p');
  const options = picker.querySelectorAll('button');
  options.forEach((button, index) => {
    button.onclick = () => {
      options.forEach((option, i) => {
        option.setAttribute('aria-pressed', i === index);
        tips[i].hidden = i !== index;
      });
      model.src = `screenshots/vehicles/${button.value}.jpg`;
      model.alt = button.textContent;
    };
  });
  picker.hidden = false;
}
