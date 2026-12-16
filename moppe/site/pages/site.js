const trailer = document.querySelector('dialog');
if (trailer) {
  const video = trailer.querySelector('video');
  document.querySelector('#watch').onclick = () => {
    trailer.showModal();
    video.play();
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
