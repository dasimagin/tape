// Each topic has a position across the ribbon and a list of message times.
const topics = [
  ['/camera', -.97, [.13, .42, .68]],
  ['/imu', -.57, [.21, .36, .56, .84]],
  ['/lidar', -.19, [.29, .62]],
  ['/pose', .19, [.17, .49, .78]],
  ['/markers', .57, [.26, .72]],
  ['/log', .97, [.37, .58, .87]],
];

// Cubic centerline segments, followed by the width vectors at their ends.
const profile = [
  [-36,236, 35,260, 121,158, 185,117, 0,55, 51,12],
  [185,117, 201,107, 208,106, 220,117, 51,12, 51,12],
  [220,117, 280,172, 325,239, 383,278, 51,12, 61,-5],
  [383,278, 402,291, 411,282, 425,265, 61,-5, 61,-5],
  [425,265, 482,196, 510,113, 682,149, 61,-5, 7,-60],
];
const limits = [0, .27, .32, .56, .63, 1];

function point(t, s) {
  const i = profile.findIndex((_, index) => t <= limits[index + 1]);
  const segment = profile[i];
  const v = (t - limits[i]) / (limits[i + 1] - limits[i]);
  const u = 1 - v;
  function axis(k) {
    return u**3 * segment[k] + 3*u*u*v * segment[k+2] +
      3*u*v*v * segment[k+4] + v**3 * segment[k+6] +
      s * (u * segment[k+8] + v * segment[k+10]);
  }
  return new DOMPoint(axis(0), axis(1) + 2*Math.sin(t*2*Math.PI)*(1-s*s));
}

const svg = document.querySelector('.tape-ribbon');
const mesh = svg.querySelector('g');
const caption = svg.querySelector('text');
const blue = 'var(--blue)', ink = 'var(--ink)', paper = 'var(--paper)';

function add(parent, tag, attrs) {
  const node = document.createElementNS(svg.namespaceURI, tag);
  for (const [key, value] of Object.entries(attrs)) node.setAttribute(key, value);
  parent.append(node);
  return node;
}

function curve(start, end, s) {
  const count = Math.ceil(Math.abs(end - start) * 200);
  return Array.from({length: count + 1}, (_, i) => {
    const p = point(start + (end - start) * (i / count), s);
    return p.x.toFixed(2) + ' ' + p.y.toFixed(2);
  }).join('L');
}

function cross(t) {
  const a = point(t, -1), b = point(t, 1);
  return 'M' + a.x + ' ' + a.y + 'L' + b.x + ' ' + b.y;
}

function line(d, stroke, width, opacity) {
  return add(mesh, 'path', {d, stroke, 'stroke-width': width, opacity, fill: 'none'});
}

// Draw the middle fold last so it covers the two ends.
const samples = [], messages = [];
const folds = [[0, .29], [.59, 1], [.29, .59]].map(([a, b]) => {
  const back = a === 0;
  const d = 'M' + curve(a, b, -1) + 'L' + curve(b, a, 1) + 'Z';
  const surface = add(mesh, 'path', {d, fill: paper, opacity: .91});
  add(mesh, 'path', {d, fill: back ? ink : blue, opacity: back ? .085 : .022});
  for (let i = Math.ceil(a * 40); i < b * 40; i++) {
    line(cross(i / 40), i % 5 ? ink : blue, i % 5 ? .78 : 1, i % 5 ? .26 : .42);
  }
  for (let j = 1; j < 20; j++) {
    if (j % 4) line('M' + curve(a, b, 1.94*j/20 - .97), ink, .75, .26);
  }
  const tracks = topics.map(([name, s, times], i) => {
    const color = back ? ink : i % 3 === 1 ? 'var(--cyan)' : blue;
    const track = line('M' + curve(a, b, s), color, Math.abs(s) > .9 ? 1.55 : 1.15, back ? .64 : .83);
    for (let j = 0; j <= 110; j++) {
      const t = a + (b-a) * (j/110);
      samples.push({p: point(t, s), t, name, surface});
    }
    for (const t of times) {
      if (t < a || t >= b) continue;
      const p = point(t, s);
      const dot = add(mesh, 'g', {transform: 'translate(' + p.x + ' ' + p.y + ')'});
      add(dot, 'circle', {r: 8, fill: color, opacity: .11});
      add(dot, 'circle', {r: 4.85, fill: paper});
      add(dot, 'circle', {r: 3.7, fill: color});
      messages.push({p, t, name, surface, dot});
    }
    return track;
  });
  return {surface, tracks, cursor: line('', blue, 1.7, .82)};
});

function visible(sample) {
  const layer = folds.findIndex(fold => fold.surface === sample.surface);
  return !folds.slice(layer + 1).some(fold => fold.surface.isPointInFill(sample.p));
}

const targets = samples.filter(visible);
const events = messages.filter(visible);
let active;

function reset() {
  if (!active) return;
  active.dot.classList.remove('selected');
  for (const fold of folds) {
    fold.cursor.setAttribute('d', '');
    for (const track of fold.tracks) track.classList.remove('selected');
  }
  caption.textContent = '';
  active = null;
}

svg.addEventListener('pointerleave', reset);
svg.addEventListener('pointercancel', reset);
svg.addEventListener('pointermove', event => {
  const q = new DOMPoint(event.clientX, event.clientY).matrixTransform(svg.getScreenCTM().inverse());
  const distance = ({p}) => Math.hypot(q.x - p.x, q.y - p.y);
  const hit = events.find(item => distance(item) < 6) ??
    targets.reduce((best, item) => distance(item) < distance(best) ? item : best);
  if (distance(hit) > 65) return reset();
  const nearest = events.filter(item => item.name === hit.name)
    .sort((a, b) => Math.abs(a.t - hit.t) - Math.abs(b.t - hit.t))[0];
  if (!nearest) return reset();
  if (active !== nearest) {
    reset();
    active = nearest;
    active.dot.classList.add('selected');
    const index = topics.findIndex(([name]) => name === active.name);
    for (const fold of folds) fold.tracks[index].classList.add('selected');
    const seconds = (active.t * 10).toFixed(3).padStart(6, '0');
    add(caption, 'tspan', {fill: blue}).textContent = active.name;
    caption.append('  \u00b7  12:04:' + seconds);
  }
  for (const fold of folds) {
    fold.cursor.setAttribute('d', fold.surface === hit.surface ? cross(hit.t) : '');
  }
});
