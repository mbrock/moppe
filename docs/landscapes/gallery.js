"use strict";

const $ = selector => document.querySelector(selector);
const dialog = $("dialog");
const game = $("#game");
const upload = $("#upload");
const shot = $("#shot");
const total = studies.reduce((n, study) => n + study.photos.length, 0);
let visible = [];
let position = 0;
let local_url;

function credit(container, photo) {
  const source = container.querySelector(".source");
  source.href = photo.source;
  source.title = photo.title;
  const license = container.querySelector(".license");
  license.href = photo.terms;
  license.textContent = photo.license;
}

function show(index) {
  position = (index + visible.length) % visible.length;
  const photo = visible[position];
  $("#photo").src = photo.file;
  $("#photo").alt = photo.caption;
  $("#jpeg").href = photo.file;
  $("#original").href = photo.original;
  $("#info").textContent =
    photo.caption + " · " + photo.author + " — " + photo.title;
  credit(dialog, photo);
  if (!dialog.open) dialog.showModal();
}

function card(photo) {
  const item = $("template").content.firstElementChild.cloneNode(true);
  const image = item.querySelector("img");
  image.src = photo.file;
  image.alt = photo.caption;
  item.querySelector("h3").textContent = photo.caption;
  item.querySelector(".source").textContent = photo.author;
  credit(item, photo);
  const index = visible.length;
  visible.push(photo);
  item.querySelector("button").onclick = () => show(index);
  return item;
}

function draw() {
  const topic = $("#topic").value;
  const rights = $("#rights").value;
  const query = $("#query").value.toLowerCase().trim();
  $("main").replaceChildren();
  visible = [];
  for (const study of studies) {
    if (topic && topic !== study.name) continue;
    const grid = document.createElement("div");
    grid.className = "grid";
    for (const photo of study.photos) {
      const family = photo.license.split(" ").slice(0, 2).join(" ");
      if (rights && rights !== family) continue;
      const fields = [study.name, photo.caption, photo.title, photo.author];
      if (!fields.join(" ").toLowerCase().includes(query)) continue;
      grid.append(card(photo));
    }
    if (!grid.childElementCount) continue;
    const section = document.createElement("section");
    const title = document.createElement("h2");
    const prompt = document.createElement("p");
    title.textContent = study.name;
    prompt.textContent = study.prompt;
    section.append(title, prompt, grid);
    $("main").append(section);
  }
  $("#count").textContent = visible.length + " / " + total;
  window.scrollTo(0, 0);
}

function compare() {
  shot.hidden = !game.value;
  if (shot.hidden) shot.removeAttribute("src");
  else if (game.value === "local") shot.src = local_url;
  else shot.src = "../../screenshots/" + game.value + ".png";
}

game.onchange = compare;
$("#choose").onclick = () => upload.click();
upload.onchange = () => {
  if (!upload.files.length) return;
  if (local_url) URL.revokeObjectURL(local_url);
  local_url = URL.createObjectURL(upload.files[0]);
  upload.value = "";
  game.querySelector('[value="local"]').hidden = false;
  game.value = "local";
  compare();
};

$("#close").onclick = () => dialog.close();
$("#prev").onclick = () => show(position - 1);
$("#next").onclick = () => show(position + 1);
dialog.onkeydown = event => {
  if (event.target === game) return;
  if (event.key === "ArrowRight") show(position + 1);
  if (event.key === "ArrowLeft") show(position - 1);
};

for (const study of studies) {
  $("#topic").add(new Option(study.name, study.name));
}
$("#topic").onchange = $("#rights").onchange = $("#query").oninput = draw;
draw();
