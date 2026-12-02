// Drawing kit for the timeline layout variations (timelineLayouts.html): the chosen timeline (A: key rows with summaries, Curves in place,
// Exposure mode from C), the Xsheet panel and the workspace around them. Needs timelineScene.js. Design exploration only, not converted to .newui.

function button(text, on, style) { return el('button', on ? 'on' : null, style, text); }

// The workspace: top bar, canvas area, right dock, bottom dock, hint bar. Returns the slots to fill.
function workspace(host, opts) {
  const ws = add(host, el('div', 'ws', { height: (opts.height || 820) + 'px' }));
  const topBar = add(ws, el('div', 'wsTop'));
  add(topBar, el('span', 'muted', null, 'bounce.curvy'), el('span', 'grow'));
  ['Tools', 'Panels', 'Scripts', 'Graph', 'Timeline'].forEach(t => add(topBar, button(t, t === 'Timeline' || (t === 'Graph' && opts.graphOn))));
  const mid = add(ws, el('div', 'wsMid'));
  const left = add(mid, el('div', 'wsLeft'));
  const canvas = add(left, el('div', 'wsCanvas'));
  const bottom = add(left, el('div', 'wsBottom', { height: (opts.bottomHeight || 300) + 'px' }));
  const right = add(mid, el('div', 'wsRight'));
  add(ws, el('div', 'wsHint', null, opts.hint || 'K key the selection   Shift+K unkey   Enter play   Tab full dope sheet'));
  return { ws, canvas, bottom, right };
}

// A right-dock panel with the standard chrome (caret, grip, title, menu, close).
function panel(host, title, open, height) {
  const p = add(host, el('div', 'panel'));
  const t = add(p, el('div', 'panelTitle'));
  add(t, el('span', 'muted', null, open ? 'v' : '>'), el('span', 'muted', null, '::'), el('span', 'grow', null, title), el('span', 'muted', null, '...  x'));
  if (open) {
    return add(p, el('div', 'panelBody', height ? { height: height + 'px' } : null));
  }
  return null;
}

// The document on the canvas at the playhead (a sketch, not the real render).
function canvasPage(host) {
  const page = add(host, el('div', 'wsPage'));
  page.innerHTML = '<svg viewBox="0 0 600 340" width="100%" height="100%">' +
    '<rect width="600" height="340" fill="#F1EEE6"/><rect y="290" width="600" height="50" fill="#BDB6A6"/>' +
    '<path d="M430 290 C445 240 420 200 452 140" stroke="#46B07A" stroke-width="10" fill="none" stroke-linecap="round"/>' +
    '<ellipse cx="190" cy="214" rx="30" ry="27" fill="#E8604C"/><circle cx="182" cy="208" r="3" fill="#2A1B17"/><circle cx="198" cy="208" r="3" fill="#2A1B17"/>' +
    '<path d="M181 222 Q190 229 199 222" stroke="#2A1B17" stroke-width="3" fill="none"/>' +
    '<ellipse cx="300" cy="70" rx="15" ry="8" fill="#F2C14E"/><path d="M296 69 L306 69 L300 48 Z" fill="#D98E04"/>' +
    '<ellipse cx="190" cy="214" rx="36" ry="33" fill="none" stroke="#FFB454" stroke-width="1.5" stroke-dasharray="4 3"/></svg>';
  return page;
}

// Rows of the timeline: the node tree with parameter rows (Keys / Curves) or exposure rows (Exposure).
function timelineRows(objs) {
  const rows = [{ label: 'Document', kind: 'doc', keys: [...new Set(SCENE.flatMap(keysOf))].sort((a, b) => a - b), depth: 0 }];
  allObjects(objs).forEach(({ o, depth }) => {
    rows.push({ label: o.name, kind: o.kind, obj: o, keys: keysOf(o), depth: depth + 1, open: o.id !== 'bg' });
    o.params.forEach(p => rows.push({ label: p.name, kind: 'param', obj: o, param: p, depth: depth + 2 }));
  });
  return rows;
}

function headRow(r, i, opts) {
  const sel = r.obj && SELECTED_OBJECTS.includes(r.obj.id) && r.kind !== 'param';
  const row = el('div', 'row' + (i % 2 ? ' stripe' : '') + (sel ? ' sel' : ''), { paddingLeft: 6 + r.depth * 12 + 'px' });
  add(row, el('span', 'tw', null, r.kind === 'param' ? '' : (r.open === false ? '>' : 'v')));
  if (r.kind !== 'param' && r.kind !== 'doc') {
    add(row, el('span', 'dot', { background: r.obj.color }));
  }
  const nm = add(row, el('span', 'nm', r.kind === 'param' ? null : { fontWeight: 600 }, r.label + ' '));
  if ((r.kind === 'layer' || r.kind === 'group') && !opts.narrow) { add(nm, el('small', null, null, r.kind)); }
  if (r.kind === 'param') {
    const expr = r.param.type === 'expr';
    add(row, el('span', 'val' + (expr ? ' expr' : ''), null, r.param.cycle ? String(drawingAt(r.obj, NOW)) : valueText(r.param, NOW)));
    add(row, el('span', 'kd' + (expr ? '' : ' here'), null, expr ? '' : '◆'));
  } else if (r.kind !== 'doc' && opts.switches !== false) {
    add(row, el('span', 'sw on', null, 'o'), el('span', 'sw solo', null, 'S'), el('span', 'sw', null, 'L'));
  }
  return row;
}

function keyLane(r, i, px) {
  const lane = el('div', 'lane' + (i % 2 ? ' stripe' : ''));
  if (r.kind === 'layer' || r.kind === 'group') {
    add(lane, el('div', 'life', { left: frameX(r.obj.life[0], px) + 'px', width: (r.obj.life[1] - r.obj.life[0]) * px + 'px', background: r.obj.color }));
  }
  if (r.kind !== 'param') {
    r.keys.forEach(f => add(lane, el('div', 'key sum', { left: frameX(f, px) + 'px' })));
    return lane;
  }
  const p = r.param;
  if (p.type === 'expr') {
    add(lane, el('div', 'exprTrack', { left: 0, width: (LAST - FIRST) * px + 'px' }, '= ' + p.expr));
    return lane;
  }
  if (p.cycle) {
    for (let f = r.obj.life[0]; f < r.obj.life[1]; f += r.obj.drawings.on) {
      add(lane, el('div', 'key step', { left: frameX(f, px) + 'px', width: '8px', height: '8px', marginLeft: '-4px', top: '8px' }));
    }
    return lane;
  }
  p.keys.forEach((k, j) => {
    const id = r.obj.id + '/' + p.name + '/';
    if (j + 1 < p.keys.length) {
      const next = p.keys[j + 1];
      const hold = k[1] === 'step' || k[2] === next[2];
      const sel = SELECTED_KEYS.has(id + k[0]) && SELECTED_KEYS.has(id + next[0]);
      add(lane, el('div', 'span' + (hold ? ' hold' : '') + (sel ? ' sel' : ''), { left: frameX(k[0], px) + 'px', width: (next[0] - k[0]) * px + 'px' }));
    }
    add(lane, el('div', 'key ' + k[1] + (SELECTED_KEYS.has(id + k[0]) ? ' sel' : ''), { left: frameX(k[0], px) + 'px' }));
  });
  return lane;
}

// Exposure mode: switches and drawings as labelled runs of frame cells; float parameters keep their keys.
function exposureLane(r, i, px) {
  const lane = el('div', 'lane' + (i % 2 ? ' stripe' : ''));
  const runs = list => list.forEach(x => add(lane, el('div', 'run' + (NOW >= x[0] && NOW < x[1] ? ' cur' : ''), { left: frameX(x[0], px) + 'px', width: (x[1] - x[0]) * px + 'px', background: x[3] }, x[2])));
  if (r.kind === 'param' && r.param.cycle) {
    const list = [];
    for (let f = r.obj.life[0]; f < r.obj.life[1]; f += r.obj.drawings.on) { list.push([f, f + r.obj.drawings.on, String(drawingAt(r.obj, f)), r.obj.color]); }
    runs(list);
    return lane;
  }
  if (r.kind === 'param' && r.param.type === 'switch') {
    const p = r.param;
    runs(p.keys.map((k, j) => [k[0], j + 1 < p.keys.length ? p.keys[j + 1][0] : LAST + 1, p.values[k[2]], r.obj.color]));
    return lane;
  }
  return keyLane(r, i, px);
}

function cellGrid(area, px) {
  for (let f = FIRST; f <= LAST; f++) {
    add(area, el('div', f % 6 === 0 ? 'grid sec' : 'grid', { left: frameX(f, px) + 'px' }));
  }
}

function curvesArea(area, px, height) {
  const svg = document.createElementNS('http://www.w3.org/2000/svg', 'svg');
  svg.setAttribute('width', (LAST - FIRST) * px + 20);
  svg.setAttribute('height', height);
  svg.style.display = 'block';
  const colours = { 'Move X': '#6FA8DC', 'Move Y': '#FFB454', 'Squash': '#46B07A' };
  SCENE[0].params.forEach(p => {
    const vs = p.keys.map(k => k[2]), lo = Math.min(...vs), hi = Math.max(...vs);
    const y = v => 10 + (1 - (v - lo) / ((hi - lo) || 1)) * (height - 20);
    let d = '';
    for (let f = FIRST; f <= LAST; f += 0.5) {
      d += (d ? ' L' : 'M') + (f * px).toFixed(1) + ' ' + y(parseFloat(valueText(p, f))).toFixed(1);
    }
    const path = document.createElementNS(svg.namespaceURI, 'path');
    path.setAttribute('d', d); path.setAttribute('fill', 'none'); path.setAttribute('stroke', colours[p.name]); path.setAttribute('stroke-width', p.name === 'Move Y' ? 2 : 1.2);
    svg.appendChild(path);
    p.keys.forEach(k => {
      const sel = SELECTED_KEYS.has('ball/' + p.name + '/' + k[0]);
      const r = document.createElementNS(svg.namespaceURI, 'rect');
      r.setAttribute('x', k[0] * px - 4); r.setAttribute('y', y(k[2]) - 4); r.setAttribute('width', 8); r.setAttribute('height', 8);
      r.setAttribute('fill', sel ? '#FFB454' : '#D0D0D0'); r.setAttribute('transform', 'rotate(45 ' + k[0] * px + ' ' + y(k[2]) + ')');
      svg.appendChild(r);
    });
  });
  area.appendChild(svg);
}

// The timeline (A with the Exposure mode). opts: mode ('keys' | 'curves' | 'exposure'), px, headWidth, bar (function filling the top bar),
// rows (filter), modeTabs (true: Keys / Curves / Exposure as tabs at the left of the bar), tools (true: show the tool row), curvesHeight.
function timeline(host, opts) {
  const px = opts.px || 16;
  const mode = opts.mode || 'keys';
  const dock = add(host, el('div', 'tl'));
  const bar = add(dock, el('div', 'bar'));
  if (opts.modeTabs) {
    ['Keys', 'Curves', 'Exposure'].forEach(m => add(bar, button(m, m.toLowerCase() === mode)));
    add(bar, el('span', 'sep'));
  }
  if (opts.bar) { opts.bar(bar); }
  if (opts.tools) {
    const tools = add(dock, el('div', 'bar tools'));
    ['All', '@Frame'].forEach(t => add(tools, button(t)));
    add(tools, el('span', 'sep'));
    ['Copy', 'Paste', 'Del'].forEach(t => add(tools, button(t)));
    add(tools, el('span', 'sep'));
    ['Smooth', 'Linear', 'Step', 'Ease...'].forEach(t => add(tools, button(t)));
    add(tools, el('span', 'sep'), el('input', 'field', { width: '32px' }), button('Ins'), button('Rem'), el('span', 'sep'), button('['), button(']'), button('Snap', true));
  }
  const body = add(dock, el('div', 'body'));
  const heads = add(body, el('div', 'heads', { width: (opts.headWidth || 250) + 'px' }));
  add(heads, el('div', 'headTop muted', null, opts.headTitle || 'Ball selected'));
  const lanes = add(body, el('div', 'lanes'));
  drawRuler(lanes, px, { onion: mode === 'exposure', markers: true });
  let rows = timelineRows(SCENE);
  if (opts.rows) { rows = rows.filter(opts.rows); }
  if (mode === 'curves') { rows = rows.filter(r => r.obj && r.obj.id === 'ball' && r.kind !== 'group'); }
  rows.forEach((r, i) => add(heads, headRow(r, i, opts)));
  const area = add(lanes, el('div', null, { position: 'relative', height: mode === 'curves' ? (opts.curvesHeight || rows.length * 24) + 'px' : null }));
  if (mode === 'curves') {
    curvesArea(area, px, opts.curvesHeight || rows.length * 24);
  } else {
    if (mode === 'exposure') { cellGrid(area, px); }
    rows.forEach((r, i) => add(area, mode === 'exposure' ? exposureLane(r, i, px) : keyLane(r, i, px)));
  }
  drawWorkShade(area, px);
  drawPlayhead(area, px);
  return dock;
}

// The standard transport for the timeline's top bar.
function transport(bar, opts = {}) {
  add(bar, el('span', 'clock', null, String(NOW).padStart(4, '0')), el('span', 'muted', { marginRight: '8px' }, '/ 48  24 fps'));
  add(bar, button('|<', false, { width: '28px', padding: 0 }), button('<', false, { width: '28px', padding: 0 }), button('Play', false, { width: '52px' }));
  add(bar, button('>', false, { width: '28px', padding: 0 }), button('>|', false, { width: '28px', padding: 0 }));
  if (opts.loop !== false) { add(bar, button('Loop', true)); }
  add(bar, el('span', 'sep'), button('Key'), button('Auto-key', true));
}

// The Xsheet panel body: frames down, columns across (drawings, switches, a key column), the current frame highlighted.
function xsheet(host, opts = {}) {
  const from = opts.from || 8, to = opts.to || 30;
  const t = add(host, el('table', 'xs'));
  const hr = add(t, el('tr'));
  add(hr, el('th', null, null, 'Fr'));
  const ball = SCENE[0], face = ball.children[0], bird = SCENE[2];
  const cols = [['Bird', bird.color, f => String(drawingAt(bird, f))], ['Mouth', face.color, f => switchAt(face.params[0], f)], ['Eyes', '#D8C3A5', f => switchAt(face.params[1], f)]];
  if (opts.keys !== false) { cols.push(['Ball Y', ball.color, f => { const k = ball.params[1].keys.find(x => x[0] === f); return k ? String(k[2]) : ''; }]); }
  cols.forEach(c => {
    const th = add(hr, el('th'));
    if (opts.thumbs) { add(th, el('div', 'thumb', { background: c[1] })); }
    add(th, el('span', 'd', { background: c[1] }), document.createTextNode(c[0]));
  });
  let prev = {};
  for (let f = from; f <= to; f++) {
    const tr = add(t, el('tr', (f === NOW ? 'now' : '') + (f % 6 === 5 ? ' sec' : '')));
    add(tr, el('td', 'f', null, String(f)));
    cols.forEach((c, j) => {
      const v = c[2](f);
      if (j === 3) { add(tr, el('td', v ? 'k' : 'held', null, v)); return; }
      const held = prev[j] === v;
      add(tr, el('td', held ? 'held' : null, null, held ? '|' : v));
      prev[j] = v;
    });
  }
  return t;
}
