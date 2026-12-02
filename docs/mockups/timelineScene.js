// Shared sample scene and drawing helpers for the timeline design variations (timelineVariations.html). Design exploration only: not converted
// to .newui. Every variation draws the same scene so they can be compared.
const FPS = 24, FIRST = 0, LAST = 48, NOW = 18, WORK = [6, 42], ONION = [16, 20], MARKERS = [{ f: 12, name: 'contact' }, { f: 36, name: 'contact' }];

const SCENE = [
  { id: 'ball', name: 'Ball', kind: 'layer', color: '#E8604C', life: [0, 48], params: [
    { name: 'Move X', type: 'float', keys: [[0, 'linear', 70], [48, 'linear', 420]] },
    { name: 'Move Y', type: 'float', keys: [[0, 'ease', 60], [12, 'ease', 280], [24, 'ease', 120], [36, 'ease', 280], [48, 'ease', 190]] },
    { name: 'Squash', type: 'float', keys: [[10, 'smooth', -0.18], [12, 'smooth', 0.4], [14, 'smooth', -0.1], [34, 'smooth', -0.18], [36, 'smooth', 0.4], [38, 'smooth', -0.1]] },
  ], children: [
    { id: 'face', name: 'Face', kind: 'group', color: '#C9A27A', life: [0, 48], params: [
      { name: 'Mouth', type: 'switch', values: ['Closed', 'Smile', 'Open', 'Sad'], keys: [[0, 'step', 1], [9, 'step', 2], [12, 'step', 3], [16, 'step', 1], [33, 'step', 2], [36, 'step', 3], [40, 'step', 1]] },
      { name: 'Eyes', type: 'switch', values: ['Open', 'Blink'], keys: [[0, 'step', 0], [11, 'step', 1], [13, 'step', 0], [35, 'step', 1], [37, 'step', 0]] },
    ], children: [] },
  ] },
  { id: 'stem', name: 'Stem', kind: 'layer', color: '#46B07A', life: [0, 48], params: [
    { name: 'Bend', type: 'float', keys: [[0, 'smooth', 0], [24, 'smooth', 28], [48, 'smooth', 0]] },
    { name: 'Wave phase', type: 'expr', expr: 'frame * 15' },
  ], children: [] },
  { id: 'bird', name: 'Bird', kind: 'layer', color: '#F2C14E', life: [6, 42], drawings: { count: 6, on: 2 }, params: [
    { name: 'Move X', type: 'float', keys: [[6, 'linear', 160], [42, 'linear', 600]] },
    { name: 'Drawing', type: 'switch', values: ['1', '2', '3', '4', '5', '6'], cycle: true },
  ], children: [] },
  { id: 'bg', name: 'Background', kind: 'layer', color: '#BDB6A6', life: [0, 48], params: [], children: [] },
];
const SELECTED_OBJECTS = ['ball'];
const SELECTED_KEYS = new Set(['ball/Move Y/12', 'ball/Move Y/24']);

function el(tag, cls, style, text) {
  const e = document.createElement(tag);
  if (cls) { e.className = cls; }
  if (style) { Object.assign(e.style, style); }
  if (text !== undefined) { e.textContent = text; }
  return e;
}
// Appends the children; returns the child when there is one (so `const bar = add(host, el(...))` names the new element), else the parent.
function add(parent, ...kids) {
  kids.forEach(k => parent.appendChild(k));
  return kids.length === 1 ? kids[0] : parent;
}
function frameX(f, px, first = FIRST) { return (f - first) * px; }
function keysOf(obj) {
  const out = [];
  obj.params.forEach(p => (p.keys || []).forEach(k => out.push(k[0])));
  (obj.children || []).forEach(c => keysOf(c).forEach(f => out.push(f)));
  return [...new Set(out)].sort((a, b) => a - b);
}
function allObjects(list = SCENE, depth = 0, out = []) {
  list.forEach(o => { out.push({ o, depth }); allObjects(o.children || [], depth + 1, out); });
  return out;
}
function drawingAt(obj, f) {
  return obj.drawings ? Math.floor((f - obj.life[0]) / obj.drawings.on) % obj.drawings.count + 1 : 0;
}
function switchAt(p, f) {
  let v = p.keys[0][2];
  p.keys.forEach(k => { if (k[0] <= f) { v = k[2]; } });
  return p.values[v];
}
// A float parameter's value at frame f (linear, or smoothstep for eased / smooth keys), formatted for a row.
function valueText(p, f) {
  if (p.type === 'expr') { return '= ' + p.expr; }
  if (p.type === 'switch') { return p.cycle ? '' : switchAt(p, f); }
  const v = valueAt(p, f);
  return Math.abs(v) < 2 ? v.toFixed(2) : v.toFixed(1);
}
function valueAt(p, f) {
  const ks = p.keys;
  let v = f <= ks[0][0] ? ks[0][2] : ks[ks.length - 1][2];
  for (let j = 0; j + 1 < ks.length; j++) {
    const a = ks[j], b = ks[j + 1];
    if (f >= a[0] && f <= b[0]) {
      let t = (f - a[0]) / (b[0] - a[0]);
      if (a[1] !== 'linear') { t = t * t * (3 - 2 * t); }
      v = a[2] + (b[2] - a[2]) * t;
    }
  }
  return v;
}
function timecode(f) {
  const s = Math.floor(f / FPS), fr = f % FPS;
  return '0:00:' + String(s).padStart(2, '0') + ':' + String(fr).padStart(2, '0');
}
// Ruler: ticks every frame, labels every `labelEvery` frames in frames and seconds; work area, onion range, markers, playhead.
function drawRuler(host, px, opts = {}) {
  const r = add(host, el('div', 'ruler', { width: (LAST - FIRST) * px + 20 + 'px' }));
  if (opts.work !== false) {
    add(r, el('div', 'work', { left: frameX(WORK[0], px) + 'px', width: (WORK[1] - WORK[0]) * px + 'px' }));
  }
  if (opts.onion) {
    add(r, el('div', 'onion', { left: frameX(ONION[0], px) + 'px', width: (ONION[1] - ONION[0]) * px + 'px' }));
  }
  for (let f = FIRST; f <= LAST; f++) {
    const major = f % (opts.labelEvery || 6) === 0;
    add(r, el('div', major ? 'tick major' : 'tick', { left: frameX(f, px) + 'px' }));
    if (major) {
      add(r, el('span', 'num', { left: frameX(f, px) + 'px' }, opts.seconds ? (f / FPS).toFixed(f % FPS ? 2 : 0) + 's' : String(f)));
    }
  }
  (opts.markers ? MARKERS : []).forEach(m => add(r, el('div', 'marker', { left: frameX(m.f, px) + 'px' }, m.name)));
  add(r, el('div', 'playflag', { left: frameX(NOW, px) + 'px' }, String(NOW)));
  return r;
}
function drawPlayhead(host, px) { add(host, el('div', 'playhead', { left: frameX(NOW, px) + 'px' })); }
function drawWorkShade(host, px) {
  add(host, el('div', 'shade', { left: 0, width: frameX(WORK[0], px) + 'px' }));
  add(host, el('div', 'shade', { left: frameX(WORK[1], px) + 'px', right: 0 }));
}
