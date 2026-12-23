// Killzone Shadow Fall launcher page. kzsf_web.py describes the pages (state.pages) and answers the
// calls (window.pywebview.api); the preview (kzsf_web.py --preview) answers them itself.
'use strict';

const ICONS = {
  home: '<path d="M3 10.5 12 3l9 7.5"/><path d="M5 9v11h14V9"/><path d="M10 20v-6h4v6"/>',
  monitor: '<rect x="2.5" y="4" width="19" height="13" rx="2.5"/><path d="M8 21h8M12 17v4"/>',
  gamepad: '<path d="M7.5 7h9a5 5 0 0 1 4.9 6l-.8 3.9a2.6 2.6 0 0 1-4.5 1.2L14 16h-4l-2.1 2.1a2.6 2.6 0 0 1-4.5-1.2L2.6 13a5 5 0 0 1 4.9-6Z"/><path d="M8 10v4M6 12h4"/><circle cx="16" cy="11" r=".6"/><circle cx="17.5" cy="13" r=".6"/>',
  bolt: '<path d="M13 2 4 14h7l-1 8 9-12h-7l1-8Z"/>',
  sliders: '<path d="M4 6h10M18 6h2M4 12h4M12 12h8M4 18h12M20 18h0"/><circle cx="16" cy="6" r="2"/><circle cx="10" cy="12" r="2"/><circle cx="18" cy="18" r="2"/>',
  folder: '<path d="M3 7a2 2 0 0 1 2-2h4l2 2h8a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2Z"/>',
  save: '<path d="M5 3h11l3 3v13a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2V5a2 2 0 0 1 2-2Z"/><path d="M7 3v5h8V3M7 21v-7h10v7"/>',
  image: '<rect x="3" y="4" width="18" height="16" rx="2.5"/><circle cx="9" cy="10" r="2"/><path d="m21 16-5-5-9 9"/>',
  file: '<path d="M14 3H7a2 2 0 0 0-2 2v14a2 2 0 0 0 2 2h10a2 2 0 0 0 2-2V8Z"/><path d="M14 3v5h5M9 13h6M9 17h6"/>',
  check: '<circle cx="12" cy="12" r="9"/><path d="m8 12 3 3 5-6"/>',
  alert: '<path d="M12 3 2 20h20L12 3Z"/><path d="M12 10v4M12 17h0"/>',
  x: '<circle cx="12" cy="12" r="9"/><path d="m9 9 6 6M15 9l-6 6"/>',
  info: '<circle cx="12" cy="12" r="9"/><path d="M12 11v6M12 7.5h0"/>',
  reset: '<path d="M3 12a9 9 0 1 0 3-6.7L3 8"/><path d="M3 3v5h5"/>',
  download: '<path d="M12 3v12M7 10l5 5 5-5M4 20h16"/>',
  heart: '<path d="M12 20s-7-4.4-9-9a4.8 4.8 0 0 1 9-3 4.8 4.8 0 0 1 9 3c-2 4.6-9 9-9 9Z"/>',
  chat: '<path d="M4 5h16v11H8l-4 4Z"/>',
  trash: '<path d="M4 7h16M9 7V4h6v3M6 7l1 13h10l1-13"/>',
  trophy: '<path d="M8 4h8v6a4 4 0 0 1-8 0Z"/><path d="M8 6H5a3 3 0 0 0 3 4M16 6h3a3 3 0 0 1-3 4M12 14v4M8 20h8"/>',
  users: '<circle cx="9" cy="8" r="3.5"/><path d="M2.5 20a6.5 6.5 0 0 1 13 0"/><path d="M16 4.5a3.5 3.5 0 0 1 0 7M18 14a6 6 0 0 1 3.5 6"/>',
};

function icon(name) {
  const svg = document.createElementNS('http://www.w3.org/2000/svg', 'svg');
  svg.setAttribute('viewBox', '0 0 24 24');
  svg.setAttribute('fill', 'none');
  svg.setAttribute('stroke', 'currentColor');
  svg.setAttribute('stroke-width', '1.8');
  svg.setAttribute('stroke-linecap', 'round');
  svg.setAttribute('stroke-linejoin', 'round');
  svg.innerHTML = ICONS[name] || '';
  return svg;
}

// h('div.class', {attr}, children...)
function h(spec, attrs, ...children) {
  const [tag, ...classes] = spec.split('.');
  const el = document.createElement(tag || 'div');
  if (classes.length) el.className = classes.join(' ');
  if (attrs && (typeof attrs !== 'object' || attrs instanceof Node || Array.isArray(attrs))) {
    children.unshift(attrs);
    attrs = null;
  }
  for (const [k, v] of Object.entries(attrs || {})) {
    if (v == null || v === false) continue;
    if (k.startsWith('on')) el.addEventListener(k.slice(2), v);
    else if (k === 'style') el.style.cssText = v;
    else el.setAttribute(k, v === true ? '' : v);
  }
  for (const child of children.flat(Infinity)) {
    if (child == null || child === false) continue;
    el.append(child instanceof Node ? child : document.createTextNode(String(child)));
  }
  return el;
}

// -- calls --------------------------------------------------------------------------------------

function previewApi() {
  const s = window.KZ_PREVIEW;
  const answers = {
    get_state: () => s,
    pads: () => ({ pads: s.pads || [] }),
    set: (key, value) => { s.values[key] = value; return value; },
    assign_key: (name, key) => s.reserved.includes(key) ? { ok: false } : (s.key_map[name] = key, { ok: true, key_map: s.key_map }),
    play: () => ({ playing: true }),
    support_prepare: () => s.support,
    support_show: () => ({}),
    support_create: () => ({ text: s.texts.sf_done.replace('{name}', s.support.support.name_hint).replace('{where}', s.support.support.where) }),
    support_cancel: () => ({}),
    health_run: () => { setTimeout(() => window.kz.event('health', s.health), 50); },
    cache_confirm_text: () => s.texts.clear_confirm,
    clear_cache: () => ({ ok: true }),
    choose_game: () => ({ game: s.game, art: s.art, icon: s.icon }),
    save_trophy_key: () => ({ state: 'unchecked', message: s.texts.trophy_key_unchecked, saved: true, trophy: { saved: true } }),
    choose_trophy_key_file: () => null,
    remove_trophy_key: () => ({ trophy: { saved: false } }),
    trophy_load: () => { setTimeout(() => window.kz.event('trophies', s.trophy_view), 400); },
    trophy_icons: (ids) => Object.fromEntries(ids.filter(i => s.trophy_icons && s.trophy_icons[i]).map(i => [i, s.trophy_icons[i]])),
    reset_controls: () => s, reset_all: () => s, set_language: () => s,
    shader_consent: (yes) => { s.shader.consent = yes ? 'yes' : 'no'; s.values.shader_share = !!yes; return { shader: s.shader, values: s.values }; },
    shader_send: () => ({ busy: true, shader: s.shader }),
    shader_preview: () => ({ shader: s.shader }),
    shader_mark_sent: () => ({ text: s.texts.ss_sent_done, shader: s.shader }),
  };
  return new Proxy({}, { get: (_, name) => (...args) => Promise.resolve(answers[name] ? answers[name](...args) : null) });
}

const api = () => window.KZ_PREVIEW ? previewApi() : window.pywebview.api;

// -- state --------------------------------------------------------------------------------------

let S = null;
const ui = { page: 'home', sub: {}, status: null, cache: '', fsr4: null, capturing: null };
const T = (key) => (S.texts[key] ?? key);

function shown(item) {
  const cond = item.show_if;
  if (!cond) return true;
  // A switch can hold true / false or '1' / '0': compare as '1' / '0'.
  const raw = S.values[cond.key];
  const value = raw === true ? '1' : raw === false ? '0' : raw;
  if (cond.in) return cond.in.includes(value);
  if (cond.not) return !cond.not.includes(value);
  return true;
}

async function setValue(key, value) {
  let r;
  try {
    r = await api().set(key, value);
  } catch (e) {
    // The options file could not be written (read-only folder, a file held by the antivirus): say so and
    // draw the page again from the values the launcher has, instead of a control showing an unsaved choice.
    message(T('save_failed'));
    renderPage();
    return;
  }
  // A preset (or a change that makes it Custom) returns every value: redraw the page.
  if (r && typeof r === 'object' && r.values) {
    S.values = r.values;
    if (r.shader) S.shader = r.shader;
    if (r.pages) S.pages = r.pages;      // the video memory budget changes which options are greyed out
    if (r.vram) S.vram = r.vram;
    if (r.recommend) S.recommend = r.recommend;
    renderPage();
    return;
  }
  S.values[key] = r;
  if (key === 'launcher_ui') { ui.page = 'home'; return render(); }  // the other look (app2.js)
  if (S.pages.some(p => JSON.stringify(p).includes(`"show_if":{"key":"${key}"`))) renderPage();
}

// -- widgets ------------------------------------------------------------------------------------

function helpText(text) {
  if (!text) return null;
  const el = h('div.help', text);
  const more = h('button.more', { hidden: true, onclick: () => {
    el.classList.toggle('open');
    more.textContent = el.classList.contains('open') ? T('less') : T('more');
  } }, T('more'));
  requestAnimationFrame(() => { if (el.scrollHeight > el.clientHeight + 2) more.hidden = false; });
  return [el, more];
}

// The reason under a select whose chosen option is greyed out or tight on this graphics card
// (kzsf_vram.option_state): written out, not only in the tooltip, so it is seen with the keyboard, a
// controller or a screen reader too.
function chosenReason(item) {
  const chosen = (item.options || []).find(o => String(o[0]) === String(S.values[item.key]));
  const st = (chosen && chosen[2]) || {};
  return (st.off || st.warn) && st.why ? st.why : '';
}

function selectControl(item) {
  const reason = chosenReason(item);
  const sel = h('select', { disabled: !!item.disabled, 'aria-label': item.label || null,
                            'aria-describedby': reason ? `why-${item.key}` : null, onchange: () => {
    const opt = item.options[sel.selectedIndex];
    setValue(item.key, opt[0]);
  } }, item.options.map(([v, label, st]) => {
    // st (video memory, kzsf_vram.option_state): off = greyed out, warn = tight / unlocked; why = the reason.
    st = st || {};
    const cls = st.off ? 'vram-off' : st.warn ? 'vram-warn' : '';
    return h('option', { selected: String(S.values[item.key]) === String(v), disabled: !!st.off, title: st.why || '',
                         class: cls }, st.short ? `${label} (${st.short})` : label);
  }));
  // The reason of the chosen option, also when it is the greyed one (a setting saved before the card was measured).
  const chosen = item.options.find(o => String(o[0]) === String(S.values[item.key]));
  sel.title = (chosen && chosen[2] && chosen[2].why) || '';
  return h('div.select', sel);
}

function toggleControl(key, label) {
  const input = h('input', { type: 'checkbox', 'aria-label': label || null, onchange: () => setValue(key, input.checked) });
  const v = S.values[key];
  input.checked = v === true || v === '1' || v === 1;
  return h('label.switch', input, h('span'));
}

function sliderControl(item) {
  const fmt = (v) => `${item.prefix || ''}${Number(v).toFixed(item.decimals || 0)}${item.unit || ''}`;
  const input = h('input', { type: 'range', min: item.min, max: item.max, step: item.step, value: S.values[item.key] });
  const pill = h('span.value-pill', fmt(input.value));
  const fill = () => input.style.setProperty('--fill', `${(input.value - item.min) * 100 / (item.max - item.min)}%`);
  let timer = null;
  input.addEventListener('input', () => {
    pill.textContent = fmt(input.value);
    fill();
    clearTimeout(timer);
    timer = setTimeout(() => setValue(item.key, Number(input.value)), 150);
  });
  fill();
  const reset = item.default != null ? h('button.icon-btn', { title: fmt(item.default), onclick: () => {
    input.value = item.default;
    input.dispatchEvent(new Event('input'));
  } }, icon('reset')) : null;
  return h('div.slider', input, pill, reset);
}

function fsr4Control() {
  const state = ui.fsr4 || (S.fsr4_ready ? { state: 'ready', text: T('fsr4_ready') } : { state: 'missing', text: T('fsr4_missing') });
  const chip = h(`span.status-chip${state.state === 'ready' ? '.ok' : state.state === 'error' ? '.error' : ''}`, state.text);
  const button = state.state === 'ready' || state.state === 'busy' ? null :
    h('button.btn', { onclick: () => { ui.fsr4 = { state: 'busy', text: '…' }; api().fsr4_download(); renderPage(); } },
      icon('download'), T('fsr4_download'));
  return [chip, button];
}

function texpackControl(item) {
  const state = ui.texpack || S.texpack || { state: 'idle', text: item.have };
  if (!ui.texpackPreset) ui.texpackPreset = item.suggested;
  const busy = state.state === 'busy';
  const sel = h('select', { disabled: busy, onchange: () => { ui.texpackPreset = item.options[sel.selectedIndex][0]; } },
    item.options.map(([v, label]) => h('option', { selected: ui.texpackPreset === v }, label)));
  const chip = h(`span.status-chip${state.state === 'ready' ? '.ok' : state.state === 'error' ? '.error' : ''}`, state.text);
  const button = busy
    ? h('button.btn.ghost', { onclick: () => api().texpack_stop() }, item.stop)
    : h('button.btn', { onclick: async () => {
        ui.texpack = { state: 'busy', text: '…' }; renderPage();
        const r = await api().texpack_build(ui.texpackPreset);
        if (r && r.error) { ui.texpack = null; message(r.error); renderPage(); }
      } }, icon('download'), item.start);
  return [h('div.select', sel), chip, button];
}

// The light strip's colour: the saved value is 'r,g,b', the picker's '#rrggbb'.
function colorControl(item) {
  const hex = (rgb) => '#' + String(rgb).split(',').map(n => Number(n).toString(16).padStart(2, '0')).join('');
  const rgb = (value) => [1, 3, 5].map(i => parseInt(value.slice(i, i + 2), 16)).join(',');
  const input = h('input.color', { type: 'color', value: hex(S.values[item.key]) });
  input.addEventListener('change', () => setValue(item.key, rgb(input.value)));
  return [input, item.presets.map(([value, label]) => h('button.btn.ghost', { onclick: () => {
    input.value = hex(value);
    setValue(item.key, value);
  } }, h('span.swatch', { style: `background:${hex(value)}` }), label))];
}

// Storage (kzsf_paths.py): the folder of the shader cache / the saves, with its state, Change, Use default and
// Open. A move in progress shows its progress line and Cancel in place of the buttons.
function pathsRow(kind) {
  const p = S.paths && S.paths[kind];
  if (!p) return null;
  const labels = S.paths.labels;
  const move = S.paths.move && S.paths.move.kind === kind ? S.paths.move : null;
  const busyOther = S.paths.move && !move;
  const chip = h(`span.status-chip${p.chip_state ? '.' + p.chip_state : ''}`, p.chip);
  let control;
  if (move) {
    control = [h('div.progress', h('div.progress-bar', { style: `width:${move.pct}%` })), h('span.paths-line', move.text),
      h('button.btn.ghost', { onclick: () => api().paths_cancel() }, labels.cancel)];
  } else {
    control = [chip,
      h('button.btn', { disabled: busyOther, onclick: () => pathsAsk(kind, api().paths_choose(kind)) }, icon('folder'), labels.change),
      p.half ? h('button.btn', { disabled: busyOther, onclick: async () => pathsStart(kind, await api().paths_resume(kind)) }, labels.resume) : null,
      p.custom ? h('button.btn.ghost', { disabled: busyOther, onclick: () => pathsAsk(kind, api().paths_reset(kind)) }, labels.use_default) : null,
      h('button.btn.ghost', { onclick: () => api().open(kind === 'cache' ? 'cache' : 'saves') }, labels.open)];
  }
  // The buttons sit under the text (three of them would squeeze the text column to a sliver).
  return h('div.row.wide', h('div', h('div.row-label', p.title), helpText(p.help),
    h('div.help', { style: 'font-family:monospace;word-break:break-all' }, p.folder),
    p.warn ? h('div.vram-note', p.warn) : null, h('div.paths-controls', control)));
}

async function pathsAsk(kind, pending) {
  const r = await pending;
  if (!r) return;
  if (r.error) return message(r.error);
  if (!r.confirm || !await confirmBox(r.confirm)) return;
  pathsStart(kind, await api().paths_apply(kind, r.chosen, !!r.reset));
}

function pathsStart(kind, r) {
  if (!r) return;
  if (r.error) return message(r.error);
  if (r.view) S.paths = r.view;
  renderPage();
}

function row(item) {
  if (item.type === 'help') return h('div.row-help', helpText(item.help));
  let control;
  let wide = false;
  switch (item.type) {
    case 'select': control = selectControl(item); break;
    case 'toggle':
      control = [item.action ? h('button.btn.ghost', { onclick: () => action(item.action.id) }, item.action.label) : null,
                 toggleControl(item.key, item.label)];
      break;
    case 'slider': control = sliderControl(item); break;
    case 'color': control = colorControl(item); wide = true; break;
    case 'fsr4': control = fsr4Control(); wide = true; break;
    case 'texpack': control = texpackControl(item); wide = true; break;
    case 'keys_info': control = h('div.keys-row', item.keys.map(k => h('span.keycap.static', k))); wide = true; break;
    case 'paths': return pathsRow(item.kind);
    case 'cache':
      control = [h('button.btn', { onclick: () => action('clear_cache') }, icon('trash'), item.button)];
      wide = true;
      return h('div.row.wide', h('div', h('div.row-label', item.label), helpText(ui.cacheText || '')), h('div.control', control));
    case 'button':
      control = h(`button.btn${item.danger ? '.danger' : ''}`, { onclick: () => action(item.id) }, icon(item.icon || 'reset'), item.button);
      return h('div.row.wide', h('div', h('div.row-label', item.label), helpText(item.help)), h('div.control', control));
  }
  if (item.type === 'toggle') wide = true;
  const reason = item.type === 'select' ? chosenReason(item) : '';
  return h(`div.row${wide ? '.wide' : ''}`, { 'data-key': item.key || null }, h('div', h('div.row-label', item.label), helpText(item.help),
    item.vram_note ? h('div.vram-note', item.vram_note) : null,
    reason ? h('div.vram-why', { id: `why-${item.key}`, role: 'note' }, reason) : null), h('div.control', control));
}

function card(section) {
  const items = (section.items || []).filter(shown);
  const head = section.title ? h('div.card-head', h('div.card-title', section.title),
    section.subtitle ? h('div.card-sub', section.subtitle) : null) : null;
  const help = section.help ? h('div.card-help', helpText(section.help)) : null;
  const body = section.grid ? h('div.grid-toggles', items.map(row)) : items.map(row);
  return h('section.card', head, help, body);
}

// -- controls -----------------------------------------------------------------------------------

const KEY_CODES = {
  Space: 'Space', ShiftLeft: 'Left Shift', ShiftRight: 'Right Shift', ControlLeft: 'Left Ctrl', ControlRight: 'Right Ctrl',
  AltLeft: 'Left Alt', AltRight: 'Right Alt', Enter: 'Return', Tab: 'Tab', Backspace: 'Backspace', CapsLock: 'CapsLock',
  Comma: ',', Period: '.', Slash: '/', Semicolon: ';', Quote: "'", BracketLeft: '[', BracketRight: ']', Minus: '-',
  Equal: '=', Backquote: '`', Backslash: '\\', Home: 'Home', End: 'End', PageUp: 'PageUp', PageDown: 'PageDown',
  ArrowUp: 'Up', ArrowDown: 'Down', ArrowLeft: 'Left', ArrowRight: 'Right', Insert: 'Insert', Delete: 'Delete',
  Escape: 'Escape', NumpadEnter: 'Keypad Enter', NumpadAdd: 'Keypad +', NumpadSubtract: 'Keypad -',
  NumpadMultiply: 'Keypad *', NumpadDivide: 'Keypad /', NumpadDecimal: 'Keypad .',
};
const MOUSE = ['Mouse Left', 'Mouse Middle', 'Mouse Right', 'Mouse 4', 'Mouse 5'];

function sdlKey(code) {
  if (KEY_CODES[code]) return KEY_CODES[code];
  let m;
  if ((m = /^Key([A-Z])$/.exec(code))) return m[1];
  if ((m = /^Digit(\d)$/.exec(code))) return m[1];
  if ((m = /^Numpad(\d)$/.exec(code))) return `Keypad ${m[1]}`;
  if ((m = /^F(\d{1,2})$/.exec(code)) && +m[1] >= 1 && +m[1] <= 12) return code;
  return null;
}

function psBadge(b) {
  const cls = { cross: '.cross', circle: '.circle', square: '.square', triangle: '.triangle' }[b.name] || '';
  const label = { options: 'OPT', touchpad_left: 'TP', touchpad_right: 'TP', move_forward: '↑', move_back: '↓',
                  move_left: '←', move_right: '→', swipe_up: 'TP↑', swipe_down: 'TP↓', swipe_left: 'TP←',
                  swipe_right: 'TP→' }[b.name] || b.label;
  return h(`span.ps${cls}${label.length > 2 ? '.wide' : ''}`, label);
}

function keysSection(section) {
  return [section.help ? h('div.banner.info', icon('info'), h('div', section.help)) : null,
    h('div.keys-grid', section.groups.map(group => h('section.card', h('div.card-head', h('div.card-title', group.title)),
      group.buttons.map(b => {
        const key = b.name in S.key_map ? S.key_map[b.name] : b.key;  // '' is unbound
        const cap = h(`button.keycap${ui.capturing === b.name ? '.capturing' : ''}`, { 'data-name': b.name,
          onclick: (e) => { e.stopPropagation(); startCapture(b.name); } }, ui.capturing === b.name ? T('press_key') : key || '—');
        return h('div.bind', psBadge(b), h('span.bind-name', (S.texts.buttons || {})[b.name] || b.label), cap);
      }))))];
}

// The controller picture (web/pads.js): the connected pad, or the one chosen here (not saved).
// Pointing at a binding lights its button; pointing at a button lights the bindings on it.
function padPicture() {
  if (typeof OwlPads === 'undefined' || !OwlPads.kinds.length) return null;
  if (ui.pads === undefined) {
    ui.pads = null;
    Promise.resolve(api().pads()).then(r => { ui.pads = (r && r.pads) || []; renderPage(); })
      .catch(() => { ui.pads = []; });
  }
  const detected = (ui.pads || [])[0];
  const browser = OwlPads.browserPads()[0];
  const fromPrompts = { 2: 'ds4', 3: 'xbox', 4: 'dualsense', 5: 'switch2pro' }[S.values.prompt_style];
  const auto = detected ? detected.kind : browser || fromPrompts || 'generic';
  const chosen = ui.padPic && ui.padPic !== 'auto' ? ui.padPic : auto;
  const box = OwlPads.element(chosen);
  ui.padBox = box;
  ui.padKind = box.dataset.pad;
  ui.padRows = new Map();
  box.addEventListener('mouseover', (e) => {
    const button = e.target.closest && e.target.closest('.btn');
    document.querySelectorAll('.bind.lit').forEach(r => r.classList.remove('lit'));
    if (!button) return;
    const name = button.id.replace(/^btn-/, '');
    OwlPads.highlight(box, [name]);
    document.querySelectorAll('.bind[data-name]').forEach(r => {
      const lit = ui.padRows.get(r.dataset.name);
      if (lit && lit().includes(name)) r.classList.add('lit');
    });
  });
  box.addEventListener('mouseleave', () => {
    OwlPads.highlight(box, []);
    document.querySelectorAll('.bind.lit').forEach(r => r.classList.remove('lit'));
  });
  const name = detected ? detected.name : browser ? OwlPads.names[browser] : null;
  const note = name ? T('pad_detected').replace('{name}', name) : T('pad_none');
  const sel = h('select', { onchange: () => { ui.padPic = sel.value; renderPage(); } },
    [['auto', T('pad_pic_auto')], ...OwlPads.kinds.map(k => [k, OwlPads.names[k]])]
      .map(([v, label]) => h('option', { value: v, selected: v === (ui.padPic || 'auto') }, label)));
  return h('section.card.padcard', h('div.card-head', h('div.card-title', T('pad_picture')), h('div.select.padpick', sel)),
    box, h('div.padnote', note, ' ', T('pad_hover_help')));
}

function padsSection(section) {
  const picture = padPicture();
  return [section.help ? h('div.banner.info', icon('info'), h('div', section.help)) : null, picture,
    h('div.keys-grid', section.groups.map(group => h('section.card', h('div.card-head', h('div.card-title', group.title)),
      group.buttons.map(b => {
        let control;
        // Read when pointed at: the select below may have changed the binding since.
        const lit = () => OwlPads.buttonsFor(b.name, b.fixed_pad ? '' : b.name in S.pad_map ? S.pad_map[b.name] : b.pad,
                                             ui.padKind);
        if (picture) ui.padRows.set(b.name, lit);
        const point = picture ? { 'data-name': b.name, onmouseenter: () => OwlPads.highlight(ui.padBox, lit()),
                                  onfocusin: () => OwlPads.highlight(ui.padBox, lit()),
                                  onmouseleave: () => OwlPads.highlight(ui.padBox, []) } : {};
        if (b.fixed_pad) control = h('span.fixed', b.fixed_pad);
        else {
          const current = b.name in S.pad_map ? S.pad_map[b.name] : b.pad;
          const sel = h('select', { onchange: () => {
            const value = section.options[sel.selectedIndex][0];
            S.pad_map[b.name] = value;
            api().set_pad(b.name, value);
          } }, section.options.map(([v, label]) => h('option', { selected: v === current }, label)));
          control = h('div.select', sel);
        }
        return h('div.bind', point, psBadge(b), h('span.bind-name', (S.texts.buttons || {})[b.name] || b.label), control);
      }))))];
}

function startCapture(name) {
  ui.capturing = name;
  renderPage();
  // Armed once this click is over, or it would be taken as the new binding.
  setTimeout(() => { ui.armed = true; }, 150);
}

function endCapture() {
  ui.capturing = null;
  ui.armed = false;
  renderPage();
}

async function assign(key) {
  const name = ui.capturing;
  if (!name) return;
  const result = await api().assign_key(name, key);
  if (!result || !result.ok) {
    const cap = document.querySelector(`.keycap[data-name="${name}"]`);
    if (cap) { cap.classList.remove('denied'); void cap.offsetWidth; cap.classList.add('denied'); }
    toast(T('reserved_key'));
    return;
  }
  S.key_map = result.key_map;
  endCapture();
}

document.addEventListener('keydown', (e) => {
  if (!ui.capturing) return;
  e.preventDefault();
  e.stopPropagation();
  if (e.code === 'Escape') { endCapture(); return; }
  assign(sdlKey(e.code));
}, true);
document.addEventListener('mousedown', (e) => {
  if (!ui.capturing || !ui.armed) return;
  e.preventDefault();
  e.stopPropagation();
  assign(MOUSE[e.button]);
}, true);
document.addEventListener('wheel', (e) => {
  if (!ui.capturing || !ui.armed) return;
  e.preventDefault();
  assign(e.deltaY < 0 ? 'Wheel Up' : 'Wheel Down');
}, { capture: true, passive: false });
document.addEventListener('contextmenu', (e) => e.preventDefault());

// -- multiplayer (beta) -------------------------------------------------------------------------

function textInput(value, attrs) {
  return h('input.text', { type: 'text', value: value || '', spellcheck: 'false', autocomplete: 'off', ...attrs });
}

function onlineAnswer(r) {
  if (!r) return;
  if (r.error) message(r.error);
  const { error, ...info } = r;
  if (info.network || info.missing) S.online = info;
  renderPage();
}

function onlinePage() {
  const o = S.online || {};
  const out = [h('div.banner.warn', icon('alert'), h('div', T('online_warning')))];
  if (!o.room) out.push(h('section.card', h('div.card-head', h('div.card-title', T('online_steps'))),
    h('div.card-help', h('div.help.open', T('online_steps_help')))));
  if (o.missing) return [...out, h('div.banner.warn', icon('x'), h('div', o.missing))];
  const net = o.network || {};
  const level = { radmin: 'ok', tailscale: 'ok', lan: 'warn' }[net.kind] || 'error';
  out.push(h('section.card', h('div.card-head', h('div.card-title', T('online_network'))),
    h(`div.game-state.${level}`, icon(level === 'ok' ? 'check' : level === 'warn' ? 'alert' : 'x'), h('div', net.text)),
    h('div.card-help', helpText(T('online_net_help'))),
    h('div.page-actions.inline',
      h('button.btn.ghost', { onclick: () => api().online_info().then(onlineAnswer) }, icon('reset'), T('online_refresh')),
      h('button.btn', { onclick: () => api().open_url('radmin') }, icon('download'), T('online_get_radmin')))));
  const busy = o.busy || ui.onlineBusy;
  const saves = [h('section.card', h('div.card-head', h('div.card-title', T('online_notes'))),
    h('div.card-help', h('div.help.open', T('online_notes_help')))),
    h('section.card', h('div.card-head', h('div.card-title', T('online_saves'))),
    h('div.card-help', h('div.help.open', T('online_saves_help'))))];
  if (o.room) {
    const room = o.room;
    out.push(h('section.card', h('div.card-head', h('div.card-title', T('online_room'))),
      h('div.room',
        h('div.room-code', room.code),
        h('button.btn', { onclick: () => { navigator.clipboard.writeText(room.code).then(() => toast(T('online_copied'))); } },
          icon('file'), T('online_copy'))),
      h('div.card-help', h('div.help.open', T(room.host ? 'online_you_host' : 'online_you_join').replace('{nickname}', room.nickname))),
      room.host ? [h('div.card-help', h('div.help.open', T('online_send'))),
        h('div.page-actions.inline', h('button.btn', { onclick: async () => {
          const r = await api().online_save_connection();
          if (r && r.text) toast(r.text);
        } }, icon('save'), T('online_save_connection')))] : null,
      h('div.page-actions.inline',
        h('button.btn.primary', { disabled: S.playing, onclick: async () => {
          const r = await api().online_play();
          if (r && r.error) { if (r.page) { ui.page = r.page; renderPage(); } message(r.error); return; }
          if (r && r.playing) { S.playing = true; renderBar(); renderPage(); }
        } }, T('online_play')),
        h('button.btn.danger', { disabled: S.playing, onclick: () => api().online_close().then(onlineAnswer) },
          icon('x'), T(room.host ? 'online_close' : 'online_leave')))));
    out.push(h('section.card', h('div.card-head', h('div.card-title', T('online_steps'))),
      h('div.card-help', h('div.help.open', T('online_steps_help')))));
    out.push(saves);
    return out;
  }
  const nick = textInput(o.nickname, { maxlength: 16, placeholder: 'Lesca' });
  out.push(h('section.card', h('div.card-head', h('div.card-title', T('online_nickname'))),
    h('div.folder', nick), h('div.card-help', { style: 'padding-top:8px' }, helpText(T('online_nickname_help')))));
  const start = (call) => async () => {
    ui.onlineBusy = true;
    renderPage();
    onlineAnswer(await call());
  };
  out.push(h('section.card', h('div.card-head', h('div.card-title', T('online_host'))),
    h('div.card-help', helpText(T('online_host_help'))),
    h('div.page-actions.inline', h('button.btn.primary', { disabled: busy,
      onclick: start(() => api().online_host(nick.value.trim())) }, busy ? T('online_working') : T('online_host_button')))));
  const code = textInput(ui.onlineCode, { maxlength: 16, placeholder: 'ABCD1234', style: 'text-transform:uppercase',
    oninput: () => { ui.onlineCode = code.value; } });
  out.push(h('section.card', h('div.card-head', h('div.card-title', T('online_join'))),
    h('div.card-help', helpText(T('online_join_help'))),
    h('div.folder', h('div.folder-path', { title: o.connection || '' }, o.connection || T('online_connection')),
      h('button.btn', { onclick: () => api().online_choose_connection().then(onlineAnswer) }, icon('folder'), T('online_choose'))),
    h('div.folder', code,
      h('button.btn.primary', { disabled: busy, onclick: start(() => api().online_join(code.value.trim(), nick.value.trim())) },
        busy ? T('online_working') : T('online_join_button')))));
  out.push(saves);
  return out;
}

// -- check my setup -----------------------------------------------------------------------------

const HEALTH_LOOK = { ok: ['ok', 'check'], warn: ['warn', 'alert'], problem: ['error', 'x'] };

function runHealth() {
  ui.healthBusy = true;
  api().health_run();
  renderPage();
}

async function healthAction(id) {
  if (id === 'choose_game' || id === 'choose_update') await chooseFolder(id);
  else {
    const r = await api().health_action(id);
    if (r && r.values) S.values = r.values;
  }
  runHealth();
}

function healthPage() {
  const health = S.health;
  const [level, mark] = health && !ui.healthBusy ? HEALTH_LOOK[health.level] : ['', 'info'];
  const summary = h('div.health-head',
    h(`div.game-state.grow${level ? `.${level}` : ''}`, icon(mark),
      h('div', ui.healthBusy || !health ? T('health_running') : health.summary)),
    h('button.btn', { disabled: ui.healthBusy, onclick: runHealth }, icon('reset'), T('health_again')));
  if (!health) return [summary, supportCard()];
  return [summary, h('section.card', health.items.map(item => {
    const [cls, sign] = HEALTH_LOOK[item.status];
    return h(`div.check.${cls}`, icon(sign),
      h('div.check-body',
        h('div.check-title', item.title, h('span.check-status', item.status_label)),
        h('div.check-detail', item.detail),
        item.fix ? h('div.check-fix', h('b', T('health_fix_label')), ' ', item.fix) : null),
      item.action ? h('button.btn', { disabled: ui.healthBusy, onclick: () => healthAction(item.action) },
        item.action_label) : null);
  })), supportCard()];
}

// Create support file (kzsf_support.py): one zip made on this PC for the GitHub issue. Hook points for another
// look: this card, supportFile() below, and the api calls support_prepare / support_show / support_create / support_cancel.
function supportCard() {
  return h('section.card', h('div.card-head', h('div.card-title', T('sf_card_title'))),
    h('div.card-help', T('sf_card_help')),
    h('div.shader-buttons',
      h('button.btn.primary', { disabled: ui.supportBusy, onclick: supportFile }, icon('file'),
        ui.supportBusy ? T('sf_preparing') : T('sf_button'))));
}

async function supportFile() {
  if (ui.supportBusy) return;
  ui.supportBusy = true;
  renderPage();
  const r = await api().support_prepare();
  ui.supportBusy = false;
  renderPage();
  if (!r) return;
  if (r.error) return message(r.error);
  if (!r.support) return;
  const v = r.support;
  for (;;) {
    const body = h('div.support-dialog', h('div.card-title', T('sf_title')),
      h('p', fmt(T('sf_intro'), { where: v.where })),
      h('div.support-list-title', h('b', T('sf_in_title')), ' ', v.size),
      h('ul.support-list', v.files.map(f => h('li', h('b', f.name), ' ', f.what))),
      v.missing.length ? h('ul.support-list.missing', v.missing.map(m => h('li', m))) : null,
      v.shortened ? h('p', T('sf_too_big_note')) : null,
      h('p', T('sf_out_title')), h('p', T('sf_check')),
      h('div.support-list-title', h('b', T('sf_steps_title'))),
      h('div.support-steps', fmt(T('sf_steps'), { name_hint: v.name_hint })));
    const choice = await modal(body, [{ label: T('sf_cancel'), value: 'cancel' }, { label: T('sf_see'), value: 'see' },
      { label: T('sf_create'), value: 'create', primary: true }], true);
    if (choice === 'see') { await api().support_show(); continue; }
    if (choice !== 'create') { api().support_cancel(); return; }
    ui.supportBusy = true; renderPage();
    const done = await api().support_create();
    ui.supportBusy = false; renderPage();
    if (done) await message(done.error || done.text);
    return;
  }
}

// -- pages --------------------------------------------------------------------------------------

function homePage() {
  const g = S.game;
  const hero = h('div.hero', S.art ? h('div.hero-img', { style: `background-image:url(${S.art})` }) : null,
    h('div.hero-text', h('h1.hero-title', 'KILLZONE'), h('div.hero-sub', 'SHADOW FALL · OWL'),
      h('div.hero-tag', h('b', 'PC'), T('home_sub'))));
  const stateIcon = { ok: 'check', warn: 'alert', error: 'x' }[g.level];
  const folder = h('section.card', h('div.card-head', h('div.card-title', T('game_folder'))),
    h('div.folder', h('div.folder-path', { title: g.game_dir || '' }, g.game_dir || '—'),
      h('button.btn', { onclick: () => chooseFolder('choose_game') }, icon('folder'), T('browse'))),
    h('div.card-help', { style: 'padding-top:8px;padding-bottom:0' }, helpText(T('game_folder_help'))),
    g.needs_update ? [h('div.card-head', h('div.card-title', T('update_folder'))),
      h('div.folder', h('div.folder-path', g.update_dir || '—'),
        h('button.btn', { onclick: () => chooseFolder('choose_update') }, icon('folder'), T('browse'))),
      h('div.card-help', { style: 'padding-top:8px;padding-bottom:0' }, helpText(T('update_folder_help')))] : null,
    h(`div.game-state.${g.level}`, icon(stateIcon), h('div', g.message)));
  const quick = h('section.card', h('div.card-head', h('div.card-title', T('quick_links'))),
    h('div.quick',
      h('button', { onclick: () => api().open('saves') }, icon('save'), T('open_saves')),
      h('button', { onclick: () => api().open('shots') }, icon('image'), T('open_shots')),
      h('button', { onclick: () => api().open('logs') }, icon('file'), T('open_logs')),
      h('button', { onclick: () => action('bug_report') }, icon('alert'), T('bug_report')),
      h('button', { onclick: () => action('benchmark') }, icon('bolt'), T('benchmark'))));
  return [hero, shaderCard(), folder, dlcCard(), setupCard(), quick, h('div.page-note', T('home_hint'))];
}

// Share my shader list (kzsf_shaders.py): the count of recipes the player's game built that OWL's list
// lacks, and the two ways to send them. Only after the player said yes (the question of the first Play).
function shaderCard() {
  const v = S.shader;
  if (!v || v.consent === 'no' || v.unavailable) return null;
  // Not asked yet: the same question the first Play asks, on the Home page, so it is seen before Play.
  if (v.consent !== 'yes') {
    return h('section.card.accent', h('div.card-head', h('div.card-title', T('ss_ask_title'))),
      h('div.card-help', T('ss_ask_what'), h('br'), T('ss_ask_why'), h('br'), T('ss_ask_how'), h('br'), T('ss_ask_check')),
      h('div.shader-buttons',
        h('button.btn.primary', { onclick: () => shaderConsent(true) }, T('ss_ask_yes')),
        h('button.btn', { onclick: () => shaderConsent(false) }, T('ss_ask_no'))));
  }
  let body;
  if (v.count == null) {
    body = h('div.card-help', T('ss_card_counting'));
  } else if (v.count === 0) {
    body = h('div.card-help', T('ss_card_thanks'));
  } else {
    body = [h('div.card-help', fmt(T('ss_card_count'), { n: v.count }), h('br'), T('ss_card_why'),
        v.parts ? [h('br'), fmt(T('ss_card_parts'), { part: v.parts[0], parts: v.parts[1] })] : null),
      h('div.shader-buttons',
        v.recomplauncher ? h('button.btn.primary', { disabled: v.busy, onclick: () => shaderSend('rl') }, T('ss_send_rl')) : null,
        h('button.btn' + (v.recomplauncher ? '' : '.primary'), { disabled: v.busy, onclick: () => shaderSend('github') }, T('ss_send_github')),
        h('button.btn', { disabled: v.busy, onclick: shaderPreview }, T('ss_see')),
        h('button.btn', { disabled: v.busy, onclick: shaderSent }, T('ss_sent')),
        v.busy ? h('span.shader-busy', T('ss_busy')) : null)];
  }
  return h('section.card.accent', h('div.card-head', h('div.card-title', T('ss_card_title'))), body);
}

async function shaderConsent(yes) {
  const r = await api().shader_consent(yes);
  if (r) { S.shader = r.shader; S.values = r.values; renderPage(); }
}

async function shaderSend(mode) {
  const r = await api().shader_send(mode);
  if (r && r.shader) { S.shader = r.shader; renderPage(); }
}

async function shaderPreview() {
  const r = await api().shader_preview();
  if (r && r.error) return message(r.error);
  if (r && r.shader) { S.shader = r.shader; renderPage(); }
}

async function shaderSent() {
  const r = await api().shader_mark_sent();
  if (!r) return;
  if (r.error) return message(r.error);
  S.shader = r.shader;
  renderPage();
  toast(r.text);
}

// The add-on folders (kzsf_dlc.py) and what was found in them.
function dlcCard() {
  const d = S.dlc || { folders: [], addons: [], problems: [], summary: '' };
  const change = async (call, ...args) => {
    const r = await api()[call](...args);
    if (!r) return;
    if (r.error) { message(r.error); return; }
    S.dlc = r.dlc;
    renderPage();
  };
  const kinds = [...new Set(d.addons.map(a => a[0]))];
  return h('section.card', h('div.card-head', h('div.card-title', T('dlc_folders'))),
    d.folders.map(folder => h('div.folder', h('div.folder-path', { title: folder }, folder),
      h('button.btn', { onclick: () => change('remove_dlc_folder', folder) }, T('dlc_remove')))),
    h('div.folder', h('button.btn', { onclick: () => change('add_dlc_folder') }, icon('folder'), T('dlc_add'))),
    h('div.card-help', { style: 'padding-top:8px' }, helpText(T('dlc_folders_help'))),
    d.summary ? h(`div.game-state.${d.addons.length ? 'ok' : 'warn'}`, icon(d.addons.length ? 'check' : 'alert'),
      h('div', d.summary, kinds.map(kind => h('div.dlc-list', `${kind}: ${
        d.addons.filter(a => a[0] === kind).map(a => a[1]).join(', ')}`)),
        d.problems.map(line => h('div.dlc-list', line)))) : null);
}

// -- trophies -----------------------------------------------------------------------------------
// The Trophies page (kzsf_trophy_page.py): the optional trophy key, then the player's own trophies read
// from their own trophy file. The view (names, grades, unlocks) arrives as the 'trophies' event and the
// icons as data URLs in small batches; all of it stays in this page's memory.

const TROPHY_KEY_EXAMPLE = '0123456789ABCDEF0123456789ABCDEF';  // made up: the format only
const fmt = (text, vars) => text.replace(/\{(\w+)\}/g, (_, k) => vars[k] ?? '');

function openTrophies() {
  ui.trophyBusy = true;
  api().trophy_load();
  renderPage();
}

// The key's state line: the answer to the last Save, else what the loaded view found.
function trophyKeyState() {
  if (ui.trophyStatus) return { level: ui.trophyStatus.level === 'checking' ? 'warn' : ui.trophyStatus.level, text: ui.trophyStatus.text };
  const key = S.trophy_view ? S.trophy_view.key : ((S.trophy || {}).saved ? 'saved' : 'none');
  switch (key) {
    case 'working': return { level: 'ok', text: T('tr_key_working') };
    case 'mismatch': return { level: 'error', text: T('trophy_key_mismatch') };
    case 'bad': return { level: 'error', text: T('tr_key_saved_bad') };
    case 'unchecked': return { level: 'warn', text: T('tr_key_unchecked_now') };
    case 'texts': return { level: 'warn', text: T('tr_texts_unreadable') };
    case 'saved': return { level: 'info', text: T('trophy_key_saved') };
    default: return { level: 'info', text: T('tr_key_none') };
  }
}

// The key is checked against the player's own trophy file and kept in user/ps4/trophy/key.txt on this PC
// only; the page never stores it.
function trophyKeyCard() {
  const k = S.trophy || { saved: false };
  const st = ui.trophyStatus;
  const busy = st && st.level === 'checking';
  const input = textInput(ui.trophyDraft || '', { type: 'password', placeholder: TROPHY_KEY_EXAMPLE, maxlength: 100 });
  const count = h('span.key-count');
  const typed = () => input.value.replace(/\s+/g, '').replace(/^0x/i, '');
  const update = () => {
    ui.trophyDraft = input.value;
    const text = typed();
    count.textContent = text ? `${text.length} / 32` : '';
    count.classList.toggle('bad', text.length > 0 && !/^[0-9a-f]{0,32}$/i.test(text));
  };
  input.addEventListener('input', update);
  update();
  const run = async (call, ...args) => {
    ui.trophyStatus = { level: 'checking', text: T('trophy_key_checking') };
    renderPage();
    const r = await api()[call](...args);
    if (!r) { ui.trophyStatus = null; renderPage(); return; }
    if (r.trophy) S.trophy = r.trophy;
    if (r.message) {
      ui.trophyStatus = { level: r.state === 'ok' ? 'ok' : r.state === 'unchecked' ? 'warn' : 'error', text: r.message };
    } else {
      ui.trophyStatus = null;
    }
    if (r.saved) ui.trophyDraft = '';
    if (r.saved || r.trophy) openTrophies(); else renderPage();
  };
  input.addEventListener('keydown', (e) => { if (e.key === 'Enter' && !busy) run('save_trophy_key', input.value); });
  const shown = trophyKeyState();
  return h('section.card', h('div.card-head', h('div.card-title', T('trophy_key'))),
    h('div.card-help', { style: 'padding-top:8px' }, h('div.help.open', T('tr_key_help'))),
    h('div.folder', input,
      h('button.btn', { disabled: busy, onclick: () => run('save_trophy_key', input.value) }, T('trophy_key_save')),
      h('button.btn', { disabled: busy, onclick: () => run('choose_trophy_key_file') }, icon('file'), T('trophy_key_file')),
      k.saved ? h('button.btn.ghost', { disabled: busy, onclick: async () => {
        const r = await api().remove_trophy_key();
        if (r && r.trophy) S.trophy = r.trophy;
        ui.trophyStatus = null;
        openTrophies();
      } }, T('trophy_key_remove')) : null),
    h('div.key-format', h('span', T('tr_key_format')), count),
    h('div.folder', h('button.btn.ghost', { onclick: () => api().open_url('trophy_key') }, icon('info'), T('trophy_key_where'))),
    h(`div.game-state.${shown.level}`,
      icon(shown.level === 'ok' ? 'check' : shown.level === 'error' ? 'x' : shown.level === 'warn' ? 'alert' : 'info'),
      h('div', shown.text)));
}

function trophyIcon(id, has, cls) {
  const url = ui.trophyIcons && ui.trophyIcons[id];
  const img = has ? h('img', { 'data-trophy': id, alt: '', draggable: 'false', src: url || null, class: url ? 'ready' : '' }) : null;
  return h(`div.t-icon${cls || ''}`, icon('trophy'), img);
}

function trophyRow(t) {
  return h(`div.t-row${t.earned ? '' : '.locked'}`, trophyIcon(t.id, t.icon),
    h('div.t-body', h('div.t-name', t.name, t.dlc ? h('span.t-dlc', T('tr_dlc')) : null),
      t.detail ? h('div.t-detail', t.detail) : null),
    h('div.t-date', t.earned && t.date ? fmt(T('tr_earned_on'), { date: t.date }) : ''));
}

function trophyList(v) {
  if (v.state !== 'ready') return [h('section.card', h('div.game-state.warn', icon('alert'), h('div', v.message)))];
  const out = [];
  const pct = v.total ? Math.round(v.earned * 100 / v.total) : 0;
  out.push(h('section.card', h('div.card-head', h('div.card-title', T('tr_list'))),
    h('div.t-summary', h('div.t-count', fmt(T('tr_total'), { earned: v.earned, total: v.total })),
      h('div.t-bar', h('div', { style: `width:${pct}%` }))),
    v.platinum_note ? h('div.card-help', { style: 'padding-top:2px' }, h('div.help.open', v.platinum_note)) : null,
    v.mode === 'grid' ? h('div.card-help', { style: 'padding-top:2px' }, h('div.help.open', T('tr_no_key_note'))) : null));
  if (v.mode === 'grid') {
    out.push(h('section.card', h('div.t-grid', v.grid.map(item =>
      h(`div.t-tile${item.earned ? '' : '.locked'}`, { title: item.earned && item.date ? fmt(T('tr_earned_on'), { date: item.date }) : '' },
        trophyIcon(item.id, true, '.big'), h('div.t-num', `#${item.id}`))))));
    return out;
  }
  for (const section of v.sections) {
    out.push(h(`section.card.grade-${section.grade}`,
      h('div.t-head', h('span.t-medal'), h('span.t-grade', section.title),
        h('span.t-of', fmt(T('tr_earned_of'), { earned: section.earned, total: section.total }))),
      section.trophies.map(trophyRow)));
  }
  return out;
}

function trophiesPage() {
  const v = S.trophy_view;
  const out = [trophyKeyCard()];
  if (ui.trophyBusy) out.push(h('div.t-busy', h('span.spinner'), T('tr_loading')));
  if (v) out.push(...trophyList(v));
  return out;
}

// The icons of the view, 12 at a time, put into the page as they arrive.
async function loadTrophyIcons(v) {
  if (ui.trophyIconToken !== v.token) { ui.trophyIcons = {}; ui.trophyIconToken = v.token; }
  const wanted = v.mode === 'grid' ? v.grid.map(i => i.id)
    : (v.sections || []).flatMap(s => s.trophies).filter(t => t.icon).map(t => t.id);
  const ids = wanted.filter(id => !(id in ui.trophyIcons));
  const run = (ui.trophyIconRun = (ui.trophyIconRun || 0) + 1);
  for (let i = 0; i < ids.length; i += 12) {
    const r = await api().trophy_icons(ids.slice(i, i + 12));
    if (run !== ui.trophyIconRun) return;
    for (const [id, url] of Object.entries(r || {})) {
      ui.trophyIcons[id] = url;
      document.querySelectorAll(`img[data-trophy="${id}"]`).forEach(img => { img.src = url; img.classList.add('ready'); });
    }
  }
}

// What the game will start with: a few key options and their current choice; a row opens its page.
function setupCard() {
  const rows = [];
  for (const [pageId, key] of [['graphics', 'graphics_preset'], ['display', 'render_resolution'],
                               ['graphics', 'res_method'], ['graphics', 'upscale_quality'],
                               ['graphics', 'frame_gen'], ['display', 'hdr_output']]) {
    const page = S.pages.find(p => p.id === pageId);
    const item = page && page.sections.flatMap(sec => sec.items || []).find(i => i.key === key);
    if (!item || !shown(item)) continue;
    const value = S.values[key];
    const text = item.type === 'toggle' ? ((value === true || value === '1') ? T('on') : T('off'))
      : ((item.options || []).find(o => String(o[0]) === String(value)) || [null, value])[1];
    rows.push(h('button.setup-row', { onclick: () => { ui.page = pageId; document.querySelector('.scroll').scrollTop = 0; renderPage(); } },
      h('span.setup-label', item.label), h('span.setup-value', text)));
  }
  // The AI texture pack in use (the game's texture_pack setting), or Off.
  const gfx = S.pages.find(p => p.id === 'graphics');
  const pack = gfx && gfx.sections.flatMap(sec => sec.items || []).find(i => i.type === 'texpack');
  if (pack) rows.push(h('button.setup-row', { onclick: () => { ui.page = 'graphics'; document.querySelector('.scroll').scrollTop = 0; renderPage(); } },
    h('span.setup-label', pack.label), h('span.setup-value', pack.active || T('off'))));
  return h('section.card', h('div.card-head', h('div.card-title', T('home_setup'))), h('div.setup', rows));
}

function settingsPage(page) {
  const out = [];
  let sections = page.sections;
  if (page.tabs) {
    const current = ui.sub[page.id] || page.tabs[0].id;
    sections = page.tabs.find(t => t.id === current).sections;
  }
  if (page.warning) out.push(h('div.banner.warn', icon('alert'), h('div', page.warning)));
  for (const section of sections) {
    if (section.type === 'keys') out.push(keysSection(section));
    else if (section.type === 'pads') out.push(padsSection(section));
    else out.push(card(section));
  }
  if (page.actions) out.push(h('div.page-actions', page.actions.map(a =>
    h('button.btn.ghost', { onclick: () => action(a.id) }, icon('reset'), a.label))));
  if (page.note) out.push(h('div.page-note', page.note));
  return out;
}

function renderPage() {
  if (isNewLook()) return renderPageNew();
  const scroll = document.querySelector('.scroll');
  if (!scroll) return render();
  const top = scroll.scrollTop;
  let page = S.pages.find(p => p.id === ui.page);
  if (!page) { ui.page = 'home'; page = S.pages[0]; }  // a page of the new look only (Performance)
  if (page.type === 'health' && !S.health && !ui.healthBusy) return runHealth();
  if (page.type === 'trophies' && !S.trophy_view && !ui.trophyBusy) return openTrophies();
  const head = h('div.page-head', h('h1.page-title', page.type === 'home' ? '' : page.title),
    page.tabs ? h('div.subtabs', page.tabs.map(t => h(`button${(ui.sub[page.id] || page.tabs[0].id) === t.id ? '.active' : ''}`,
      { onclick: () => { ui.sub[page.id] = t.id; ui.capturing = null; renderPage(); } }, t.title))) : null);
  const update = S.update ? h('div.banner.update', icon('download'), h('div.grow', S.update.text),
    h('button.btn.ghost', { onclick: () => api().open_url('notes') }, T('update_notes')),
    h('button.btn.ghost', { onclick: () => { S.update = null; renderPage(); } }, T('update_later')),
    h('button.btn.primary', { onclick: () => action('install_update') }, T('update_now'))) : null;
  const content = h('div.content', page.type === 'home' ? null : head, update,
    page.type === 'home' ? homePage() : page.type === 'online' ? onlinePage()
      : page.type === 'health' ? healthPage() : page.type === 'trophies' ? trophiesPage() : settingsPage(page));
  scroll.replaceChildren(content);
  scroll.scrollTop = top;
  document.querySelectorAll('.nav-item').forEach(n => n.classList.toggle('active', n.dataset.page === ui.page));
  renderBar();
}

function renderBar() {
  if (isNewLook()) return renderBarNew();
  const bar = document.querySelector('.actionbar');
  if (!bar) return;
  const g = S.game;
  let text = g.message;
  let dot = g.level;
  if (ui.status && ui.status.text) { text = ui.status.text; dot = ui.status.busy ? 'busy' : 'ok'; }
  else if (S.playing) { text = T('preparing'); dot = 'busy'; }
  // Free memory is low: the game's shader warm-up will run lighter or not at all (a snapshot, no promise).
  bar.replaceChildren(
    h('div.status-col', h('div.status', h(`span.dot.${dot}`), h('span', text)),
      S.warmup ? h('div.warmup-note', { title: S.warmup }, S.warmup) : null),
    h('button.play', { disabled: S.playing || !g.ok || (ui.status && ui.status.busy), onclick: play },
      S.playing ? T('playing') : T('play')));
}

const theme = () => S.values.launcher_theme || 'vektan';

async function setTheme(id) {
  if (id === theme()) return;
  S.values.launcher_theme = id;
  document.documentElement.dataset.theme = id;
  render();
  S.values.launcher_theme = await api().set('launcher_theme', id);
}

function render() {
  if (applyLook()) return renderNew();
  document.documentElement.dataset.theme = theme();
  const app = document.getElementById('app');
  const nav = h('nav.nav', S.pages.map(p => h(`button.nav-item${p.id === ui.page ? '.active' : ''}`,
    { 'data-page': p.id, onclick: () => { ui.page = p.id; ui.capturing = null; document.querySelector('.scroll').scrollTop = 0;
      if (p.type === 'health' && !ui.healthBusy) runHealth();
      else if (p.type === 'trophies') openTrophies();  // the unlocks may have changed since the last visit
      else renderPage(); } },
    icon(p.icon), p.title, p.badge ? h('span.nav-badge', p.badge) : null)));
  const side = h('aside.sidebar',
    h('div.brand', h('div.brand-icon', { style: S.icon ? `background-image:url(${S.icon})` : '' }),
      h('div.brand-name', 'KILLZONE', h('small', 'SHADOW FALL · OWL'))),
    nav,
    h('div.sidebar-foot',
      h('div.foot-label', T('theme')),
      h('div.lang.theme', [['vektan', 'Vektan'], ['helghast', 'Helghast']].map(([id, name]) =>
        h(`button${theme() === id ? '.active' : ''}`, { onclick: () => setTheme(id) }, h(`span.swatch.${id}`), name))),
      h('div.lang', ['es', 'en'].map(code => h(`button${S.lang === code ? '.active' : ''}`,
        { onclick: () => setLanguage(code) }, code.toUpperCase()))),
      h('div.foot-label', T('support')),
      h('div.links',
        h('button.link-btn.paypal', { title: T('donate'), onclick: () => api().open_url('donate') }, icon('heart'), 'PayPal')),
      h('div.version', h('b', `OWL ${S.owl_version || ''}`), ` by ${S.owl_author || 'Buser'}`, h('br'),
        `based on Lesca's port v${S.version}`)));
  const main = h('main.main', h('div.scroll'), h('footer.actionbar'));
  app.replaceChildren(side, main);
  renderPage();
}

// -- actions ------------------------------------------------------------------------------------

// locked: the backdrop does not close it (only a button does).
function modal(text, buttons, locked) {
  return new Promise(resolve => {
    const root = document.getElementById('modal-root');
    const close = (value) => { root.replaceChildren(); resolve(value); };
    root.replaceChildren(h('div.modal-back', { onclick: (e) => { if (!locked && e.target === e.currentTarget) close(null); } },
      h('div.modal', h('p', text), h('div.buttons', buttons.map(b =>
        h(`button.btn${b.primary ? '.primary' : b.danger ? '.danger' : ''}`, { onclick: () => close(b.value) }, b.label))))));
  });
}

const confirmBox = (text) => modal(text, [{ label: T('cancel'), value: false }, { label: T('yes'), value: true, primary: true }]);
const message = (text) => modal(text, [{ label: T('ok'), value: true, primary: true }]);

// The benchmark numbers of kzsf_report.benchmark, with a button that copies them as text.
async function showBenchmark() {
  const r = await api().benchmark();
  if (!r) return;
  if (r.none) return message(r.none);
  const body = h('div', h('div.card-title', r.title),
    h('div.bench', r.rows.map(([label, value]) => [h('span', label), h('b', value)])),
    r.notes.map(note => h('div.bench-note', note)));
  if (!await modal(body, [{ label: T('close'), value: false }, { label: T('bench_copy'), value: true, primary: true }])) return;
  navigator.clipboard.writeText(r.text).then(() => toast(T('bench_copied')));
}

function toast(text) {
  document.querySelectorAll('.toast').forEach(t => t.remove());
  const el = h('div.toast', text);
  document.body.append(el);
  setTimeout(() => el.remove(), 2500);
}

async function action(id) {
  switch (id) {
    case 'bug_report': {
      const r = await api().bug_report();
      if (!r) return;
      if (r.error) return message(r.error);
      if (await confirmBox(r.text)) api().open_url('issues');
      return;
    }
    case 'benchmark':
      return showBenchmark();
    case 'clear_cache': {
      if (!await confirmBox(await api().cache_confirm_text())) return;
      const r = await api().clear_cache();
      if (r && r.error) message(r.error); else toast(T('cleared'));
      return;
    }
    case 'reset_all':
      if (!await confirmBox(T('reset_all_confirm'))) return;
      S = await api().reset_all();
      return renderPage();
    case 'reset_controls':
      S = await api().reset_controls();
      return renderPage();
    case 'check_updates_now':
      return api().check_updates(false);
    case 'open_bin':
      return api().open_bin();
    case 'create_shortcut': {
      const r = await api().create_shortcut();
      if (r && r.error) message(r.error); else if (r) toast(r.text);
      return;
    }
    case 'rollback':
      return owlRollback();  // web/rollback.js
    case 'install_update': {
      if (!await confirmBox(S.update.confirm)) return;
      const r = await api().install_update();
      if (r && r.error) message(r.error);
      return;
    }
  }
}

async function chooseFolder(call) {
  const r = await api()[call]();
  if (!r) return;
  S.game = r.game;
  if ('dlc' in r) S.dlc = r.dlc;
  if ('art' in r) { S.art = r.art; S.icon = r.icon; return render(); }
  renderPage();
}

async function setLanguage(code) {
  if (code === S.lang) return;
  S = await api().set_language(code);
  document.documentElement.lang = code;
  render();
}

async function play(anyway) {
  const r = await api().play(anyway === true);
  // The shader list question, once: both answers go on to the game.
  if (r && r.shader_ask) {
    const a = r.shader_ask;
    const yes = await modal(h('div', h('div.card-title', a.title), a.lines.map(line => h('div.ask-line', line))),
      [{ label: a.no, value: false }, { label: a.yes, value: true, primary: true }], true);
    const done = await api().shader_consent(yes === true);
    if (done) { S.shader = done.shader; S.values = done.values; }
    return play(anyway);
  }
  // Something the setup check found, shown once before the game.
  if (r && r.health) {
    const choice = await modal(r.health, [{ label: T('health_play_anyway'), value: 'play' },
      { label: T('health_open_check'), value: 'check', primary: true }]);
    if (choice === 'play') return play(true);
    if (choice === 'check') { ui.page = 'health'; runHealth(); }
    return;
  }
  if (r && r.error) {
    if (r.page) { ui.page = r.page; renderPage(); }
    message(r.error);
    return;
  }
  if (r && r.playing) { S.playing = true; renderBar(); }
}

// A failed start after options changed: restore those of the last start that worked (kzsf_undo).
async function offerUndo(data) {
  const choice = await modal(data.text, [{ label: data.logs, value: 'logs' }, { label: data.later, value: null },
    { label: data.restore, value: 'restore', primary: true }]);
  if (choice === 'logs') return api().open('run_logs');
  if (choice !== 'restore') return;
  const r = await api().restore_settings();
  if (r.error) return message(r.error);
  S = r.state;
  render();
  if (r.ok) toast(r.text); else message(r.text);
}

// Events from kzsf_web.py (Api._emit).
window.kz = {
  event(kind, data) {
    if (!S) return;
    switch (kind) {
      case 'rollback': owlRollbackEvent(data); break;  // web/rollback.js
      case 'health': S.health = data; ui.healthBusy = false; if (ui.page === 'health') renderPage(); break;
      case 'paths':
        if (data.view) S.paths = data.view; else if (S.paths) S.paths.move = data.move;
        if (ui.page === 'advanced' || ui.page === 'performance') renderPage();
        if (data.text) message(data.text);
        break;
      case 'cache': ui.cache = data.size; ui.cacheText = data.text; if (ui.page === 'advanced' || ui.page === 'performance') renderPage(); break;
      case 'fsr4': ui.fsr4 = data; if (data.state === 'ready') S.fsr4_ready = true; renderPage(); break;
      case 'texpack': ui.texpack = data; renderPage(); break;
      case 'update': S.update = data; renderPage(); break;
      case 'shader': S.shader = data; if (ui.page === 'home' || ui.page === 'performance') renderPage(); break;
      case 'shader_sent':
        S.shader = data.shader;
        renderPage();
        if (data.error) message(data.error); else if (data.text) message(data.text);
        break;
      case 'trophies': S.trophy_view = data; ui.trophyBusy = false; if (ui.page === 'trophies') renderPage(); loadTrophyIcons(data); break;
      case 'status': ui.status = data; renderBar(); break;
      case 'playing': S.playing = data.playing; renderBar(); if (ui.page === 'online') renderPage(); break;
      case 'online':
        ui.onlineBusy = false;
        if (data.error) message(data.error);
        { const { error, ...info } = data; S.online = info; }
        if (ui.page === 'online') renderPage();
        break;
      case 'state': { const playing = S.playing; S = data; S.playing = playing; render(); break; }
      case 'undo': offerUndo(data); break;
      case 'message':
        if (data.logs) modal(data.text, [{ label: T('close'), value: false }, { label: T('open_logs_q'), value: true, primary: true }])
          .then(v => v && api().open('run_logs'));
        else message(data.text);
        break;
    }
  },
};

async function start() {
  S = await api().get_state();
  document.documentElement.lang = S.lang;
  render();
  api().ready();
}

if (window.KZ_PREVIEW) start();
else if (window.pywebview && window.pywebview.api && window.pywebview.api.get_state) start();
else window.addEventListener('pywebviewready', start, { once: true });
