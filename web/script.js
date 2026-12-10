for (const frame of document.querySelectorAll('.frame')) {
  const input = frame.querySelector('input');
  input.addEventListener('input', () => frame.style.setProperty('--split', input.value + '%'));
}

const slides = [...document.querySelectorAll('.slide')];
const names = document.querySelector('.names');
const hint = document.querySelector('.hint');
const buttons = slides.map((slide) => {
  const button = document.createElement('button');
  button.type = 'button';
  button.textContent = slide.dataset.name;
  button.addEventListener('click', () => { show(slide); sweep(slide); });
  // Start loading the pictures early so they are ready by the click.
  const load = () => slide.querySelectorAll('img').forEach((img) => { img.loading = 'eager'; });
  button.addEventListener('pointerenter', load);
  button.addEventListener('focus', load);
  names.append(button);
  return button;
});
function show(current) {
  slides.forEach((slide, i) => {
    slide.hidden = slide !== current;
    if (slide === current) buttons[i].setAttribute('aria-current', 'true');
    else buttons[i].removeAttribute('aria-current');
  });
  hint.innerHTML = current.querySelector('p').innerHTML;
}
// Slide the divider in when a comparison opens, unless it gets grabbed first.
let run = 0;
function sweep(slide) {
  const frame = slide.querySelector('.frame');
  const input = frame.querySelector('input');
  const id = ++run;
  const start = performance.now();
  const end = Number(slide.dataset.split) || 50;
  const set = (value) => { input.value = value; frame.style.setProperty('--split', value + '%'); };
  if (matchMedia('(prefers-reduced-motion: reduce)').matches) { set(end); return; }
  const step = (now) => {
    if (id !== run) return;
    const t = Math.min((now - start) / 600, 1);
    set(end + (92 - end) * (1 - t) ** 3);
    if (t < 1) requestAnimationFrame(step);
  };
  set(92);
  requestAnimationFrame(step);
}
document.querySelector('.view').addEventListener('pointerdown', () => { run++; });
document.querySelector('.view').addEventListener('keydown', () => { run++; });
// Move the names out of the way while dragging.
const viewer = document.querySelector('.viewer');
viewer.addEventListener('pointerdown', (event) => { if (event.target.matches('input')) viewer.classList.add('dragging'); });
for (const type of ['pointerup', 'pointercancel']) addEventListener(type, () => viewer.classList.remove('dragging'));
show(slides[0]);

const large = document.querySelector('.large');
for (const link of document.querySelectorAll('.grid a')) {
  link.addEventListener('click', (event) => {
    event.preventDefault();
    large.querySelector('img').src = link.href;
    large.querySelector('img').alt = link.querySelector('img').alt;
    large.showModal();
  });
}
large.querySelector('button').addEventListener('click', () => large.close());
large.addEventListener('click', (event) => { if (event.target === large) large.close(); });
