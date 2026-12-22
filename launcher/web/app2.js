// The launcher's new look (style2.css, layout.js). Same state (S), same calls (api()) and the same widgets as
// app.js (card, row, selectControl, keysSection, healthPage, ...): only the structure and the styling are new,
// so every setting writes what it always wrote. On when "launcher_ui" is 'new' (Advanced > Launcher look),
// KZSF_LAUNCHER_LOOK=new (S.look_env) or ?ui=new in the browser launcher's address; ?ui=classic turns it off.

Object.assign(ICONS, {
  play: '<path d="M7.5 4.8v14.4a.8.8 0 0 0 1.2.7l11.3-7.2a.8.8 0 0 0 0-1.4L8.7 4.1a.8.8 0 0 0-1.2.7Z"/>',
  gauge: '<path d="M4.6 18.5a9 9 0 1 1 14.8 0"/><path d="m12 13.5 4.2-4.7"/><circle cx="12" cy="13.5" r="1.4"/>',
  help: '<circle cx="12" cy="12" r="9"/><path d="M9.6 9.4a2.5 2.5 0 0 1 4.9.7c0 1.7-2.5 2.2-2.5 3.9M12 17.2h0"/>',
});

// -- which look --------------------------------------------------------------------------------------

function lookQuery() {
  try {
    const value = new URLSearchParams(window.location.search).get('ui');
    return value === 'new' || value === 'classic' ? value : '';
  } catch (_) { return ''; }
}

function look() {
  return lookQuery() || (S && S.look_env) || (S && S.values && S.values.launcher_ui) || 'classic';
}

function isNewLook() { return !!S && look() === 'new'; }

// Turns on the look's stylesheet and off the other one. True: the new look.
function applyLook() {
  const on = isNewLook();
  const classic = document.getElementById('css-classic');
  const fresh = document.getElementById('css-new');
  if (classic) classic.media = on ? 'not all' : 'all';
  if (fresh) fresh.media = on ? 'all' : 'not all';
  document.documentElement.dataset.look = on ? 'new' : 'classic';
  return on;
}

let layoutMemo = null;
function layoutNew() {
  if (!layoutMemo || layoutMemo.pages !== S.pages || layoutMemo.lang !== S.lang) {
    layoutMemo = { pages: S.pages, lang: S.lang, layout: owlLayout(S.pages, T) };
  }
  return layoutMemo.layout;
}
const pageNew = (id) => layoutNew().all.find(p => p.id === id);
const gbText = (mb) => { const gb = mb / 1024; return Math.abs(gb - Math.round(gb)) < 0.15 ? String(Math.round(gb)) : gb.toFixed(1); };
const isOn = (v) => v === true || v === '1' || v === 1;

// -- frame ---------------------------------------------------------------------------------------------

function renderNew() {
  applyLook();
  document.documentElement.dataset.theme = theme();
  const app = document.getElementById('app');
  const L = layoutNew();
  if (!pageNew(ui.page)) ui.page = 'home';
  const navItem = (p) => h(`button.nav-item${p.id === ui.page ? '.active' : ''}`, {
    'data-page': p.id, title: p.title, 'aria-current': p.id === ui.page ? 'page' : null, onclick: () => goPage(p.id),
  }, icon(p.icon), h('span.nav-label', p.title), p.badge ? h('span.nav-badge', p.badge) : null);
  const rail = h('aside.rail',
    h('div.brand', h('div.brand-icon', { style: S.icon ? `background-image:url(${S.icon})` : '' }),
      h('div.brand-text', h('b', 'KILLZONE'), h('small', 'SHADOW FALL · OWL'))),
    h('nav.nav', { 'aria-label': 'OWL' }, L.primary.map(navItem),
      h('div.nav-group', h('span', T('ui_nav_more'))), L.more.map(navItem)),
    h('div.rail-foot',
      h('div.pad-hint', { hidden: !ui.padSeen }, T('ui_pad_hint')),
      h('div.seg', { role: 'group', 'aria-label': T('language') }, ['es', 'en'].map(code =>
        h(`button${S.lang === code ? '.active' : ''}`, { 'aria-pressed': String(S.lang === code), onclick: () => setLanguage(code) },
          code.toUpperCase()))),
      h('div.seg.theme', { role: 'group', 'aria-label': T('theme') }, [['vektan', 'Vektan'], ['helghast', 'Helghast']].map(([id, name]) =>
        h(`button${theme() === id ? '.active' : ''}`, { title: name, 'aria-pressed': String(theme() === id), onclick: () => setTheme(id) },
          h(`span.swatch.${id}`), h('span.seg-label', name)))),
      h('button.link', { title: T('donate'), onclick: () => api().open_url('donate') }, icon('heart'), h('span', T('donate'))),
      h('div.version', h('b', `OWL ${S.owl_version || ''}`), h('span.by', ` by ${S.owl_author || 'Buser'}`), h('br'),
        h('span.based', `based on Lesca's port v${S.version}`))));
  const main = h('main.main', h('div.scroll'), h('footer.actionbar'));
  app.replaceChildren(rail, main);
  renderPageNew();
}

function goPage(id, focusNav) {
  const page = pageNew(id);
  if (!page) return;
  ui.page = id;
  ui.capturing = null;
  const scroll = document.querySelector('.scroll');
  if (scroll) scroll.scrollTop = 0;
  if (page.type === 'health' && !ui.healthBusy) runHealth();
  else if (page.type === 'trophies') openTrophies();  // the unlocks may have changed since the last visit
  else renderPage();
  if (focusNav) {
    const nav = document.querySelector(`.nav-item[data-page="${id}"]`);
    if (nav) nav.focus({ preventScroll: true });
  }
}

function renderPageNew() {
  const scroll = document.querySelector('.scroll');
  if (!scroll || !document.querySelector('.rail')) return renderNew();
  const top = scroll.scrollTop;
  // The focus stays on the same control after a redraw (keyboard and controller).
  const active = document.activeElement;
  const focusAt = active && scroll.contains(active) ? focusables().indexOf(active) : -1;
  let page = pageNew(ui.page);
  if (!page) { ui.page = 'home'; page = pageNew('home'); }
  if (page.type === 'health' && !S.health && !ui.healthBusy) return runHealth();
  if (page.type === 'trophies' && !S.trophy_view && !ui.trophyBusy) return openTrophies();
  const update = S.update ? h('div.banner.update', icon('download'), h('div.grow', S.update.text),
    h('button.btn.ghost', { onclick: () => api().open_url('notes') }, T('update_notes')),
    h('button.btn.ghost', { onclick: () => { S.update = null; renderPage(); } }, T('update_later')),
    h('button.btn.primary', { onclick: () => action('install_update') }, T('update_now'))) : null;
  let body;
  if (page.type === 'home') {
    body = homeNew();
  } else {
    const current = page.tabs ? (ui.sub[page.id] || page.tabs[0].id) : null;
    const head = h('header.page-head',
      h('div.page-head-text', h('h1.page-title', page.title), page.desc ? h('p.page-desc', page.desc) : null),
      page.tabs ? h('div.subtabs', { role: 'tablist' }, page.tabs.map(t => h(`button${current === t.id ? '.active' : ''}`, {
        role: 'tab', 'aria-selected': String(current === t.id),
        onclick: () => { ui.sub[page.id] = t.id; ui.capturing = null; renderPage(); } }, t.title))) : null);
    const inner = page.type === 'online' ? onlinePage() : page.type === 'health' ? helpNew()
      : page.type === 'trophies' ? trophiesPage() : page.id === 'performance' ? [shaderCard(), settingsPage(page)]
      : settingsPage(page);
    body = [head, inner];
  }
  const content = h(`div.content.page-${page.id}`, update, body);
  scroll.replaceChildren(content);
  scroll.scrollTop = top;
  document.querySelector('.main').classList.toggle('is-home', page.type === 'home');
  document.querySelectorAll('.nav-item').forEach(n => {
    const on = n.dataset.page === ui.page;
    n.classList.toggle('active', on);
    if (on) n.setAttribute('aria-current', 'page'); else n.removeAttribute('aria-current');
  });
  showReasons(content);
  dropEchoTitles(content);
  renderBar();
  if (focusAt >= 0) {
    const el = focusables()[focusAt];
    if (el) el.focus({ preventScroll: true });
  }
}

// A greyed (or tight) choice that is the saved one: its reason as a line under the label, not only as a tooltip.
function showReasons(root) {
  root.querySelectorAll('.row').forEach(row => {
    const sel = row.querySelector('.select select');
    if (!sel || !sel.title || row.querySelector('.why')) return;
    const label = row.firstElementChild;
    if (label) label.append(h('div.why', icon('info'), h('span', sel.title)));
  });
}

// -- play bar and status ---------------------------------------------------------------------------------

function statusChips() {
  const g = S.game;
  const chips = [];
  chips.push({ level: !g.ok ? (g.level === 'error' ? 'error' : 'warn') : g.level === 'warn' ? 'warn' : 'ok',
    text: g.ok ? T('ui_st_game_ok') : T('ui_st_game_missing'), title: g.message, go: 'health' });
  const v = S.vram || {};
  if (S.warmup) chips.push({ level: 'warn', text: T('ui_st_mem_low'), title: S.warmup, go: 'performance' });
  else if (v.mb) chips.push({ level: 'ok', text: fmt(T('ui_st_vram'), { gb: gbText(v.mb) }), title: v.line || '', go: 'performance' });
  else if (v.kind === 'integrated') chips.push({ level: 'info', text: T('ui_st_vram_shared'), title: v.line || '', go: 'performance' });
  chips.push(isOn(S.values.precompile)
    ? { level: 'ok', text: T('ui_st_shaders_ok'), go: 'performance' }
    : { level: 'warn', text: T('ui_st_shaders_off'), go: 'performance' });
  if (S.health) {
    const level = { ok: 'ok', warn: 'warn', problem: 'error' }[S.health.level] || 'info';
    chips.push({ level, text: S.health.summary, go: 'health' });
  } else {
    chips.push({ level: 'info', text: T('health_nav'), go: 'health' });
  }
  const mark = { ok: 'check', warn: 'alert', error: 'x', info: 'info' };
  return h('div.chips', chips.map(c => h(`button.chip.${c.level}`, { title: c.title || c.text, onclick: () => goPage(c.go) },
    icon(mark[c.level] || 'info'), h('span', c.text))));
}

function statusLine(line) {
  return h('div.status', { title: line.text }, h(`span.dot.${line.level}`), h('span.status-text', line.text));
}

function renderBarNew() {
  const g = S.game;
  const busy = !!(ui.status && ui.status.busy);
  const disabled = S.playing || !g.ok || busy;
  const playButton = (cls) => h(`button.play${cls}`, { disabled, 'data-play': '1', onclick: play },
    icon('play'), h('span', S.playing ? T('playing') : T('play')));
  let line = null;  // what is happening now (preparing, a game running)
  if (ui.status && ui.status.text) line = { level: busy ? 'busy' : 'ok', text: ui.status.text };
  else if (S.playing) line = { level: 'busy', text: T('preparing') };
  const slot = document.querySelector('.hero2-play');
  if (slot) {
    slot.replaceChildren(...[playButton('.play-xl'), line ? statusLine(line) : statusChips(),
      S.warmup && !line ? h('div.hero-note', S.warmup) : null].filter(Boolean));
  }
  const bar = document.querySelector('.actionbar');
  if (!bar) return;
  if (slot) { bar.replaceChildren(); return; }
  bar.replaceChildren(h('div.status-col', statusLine(line || { level: g.level, text: g.message })), playButton(''));
}

// -- Home ------------------------------------------------------------------------------------------------

function homeNew() {
  const g = S.game;
  const hero = h('section.hero2', S.art ? h('div.hero2-img', { style: `background-image:url(${S.art})` }) : null,
    h('div.hero2-body',
      h('div.hero2-title', h('div.eyebrow', h('b', 'PC'), `OWL ${S.owl_version || ''} · ${T('home_sub')}`),
        h('h1', 'KILLZONE'), h('div.hero2-sub', 'SHADOW FALL')),
      h('div.hero2-play')));
  const out = [hero];
  if (!g.ok) out.push(h('h2.section-title', T('ui_setup_first')), folderCardNew());
  out.push(recommendCard());
  const v = S.shader;
  // The shader list card only when it asks or has something to send; otherwise it lives on Performance.
  if (v && !v.unavailable && v.consent !== 'no' && (v.consent !== 'yes' || v.count > 0 || v.busy)) out.push(shaderCard());
  out.push(setupCard());
  out.push(h('div.quick-row',
    h('button.btn.ghost', { onclick: () => api().open('saves') }, icon('save'), T('open_saves')),
    h('button.btn.ghost', { onclick: () => api().open('shots') }, icon('image'), T('open_shots')),
    h('button.btn.ghost', { onclick: () => api().open('logs') }, icon('file'), T('open_logs')),
    h('button.btn.ghost', { onclick: () => goPage('health') }, icon('check'), T('health_nav'))));
  out.push(h('div.page-note', T('home_hint')));
  return out;
}

// "Recommended for your PC": what Auto picks from the graphics card (kzsf_web.Api._recommend). Using it is the
// same call as choosing Auto in the Graphics preset menu.
function recommendCard() {
  const r = S.recommend;
  if (!r) return null;
  const active = S.values.graphics_preset === 'auto';
  // Already the same choice by hand: nothing to apply.
  const same = !active && S.values.graphics_preset === r.preset && (r.method === 'native' || S.values.res_method === r.method);
  const gfx = S.pages.find(p => p.id === 'graphics');
  const item = gfx && gfx.sections.flatMap(s => s.items || []).find(i => i.key === 'graphics_preset');
  const current = item ? ((item.options.find(o => String(o[0]) === String(S.values.graphics_preset)) || [])[1] || '') : '';
  const line = fmt(T('ui_rec_line'), { card: r.card || T('ui_rec_card_unknown'), preset: r.preset_label, method: r.method_label });
  const sub = active ? T('ui_rec_active') : same ? T('ui_rec_match') : fmt(T('ui_rec_custom'), { preset: current });
  return h('section.card.rec',
    h('div.rec-icon', icon('bolt')),
    h('div.rec-body', h('div.card-title', T('ui_rec_title')), h('div.rec-line', line), h('div.rec-sub', sub)),
    h('div.rec-actions',
      active || same ? h('span.chip.ok.static', icon('check'), h('span', T('ui_rec_in_use')))
        : h('button.btn.primary', { onclick: async () => {
            if (await confirmBox(`${line}\n\n${sub}`)) setValue('graphics_preset', 'auto');
          } }, T('ui_rec_apply')),
      h('button.btn.ghost', { onclick: () => goPage('graphics') }, T('ui_rec_tune'))));
}

// The game folder (and the update folder when one is needed), as on the classic Home page.
function folderCardNew() {
  const g = S.game;
  const mark = { ok: 'check', warn: 'alert', error: 'x' }[g.level] || 'info';
  return h('section.card', h('div.card-head', h('div.card-title', T('game_folder'))),
    h('div.folder', h('div.folder-path', { title: g.game_dir || '' }, g.game_dir || '—'),
      h('button.btn', { onclick: () => chooseFolder('choose_game') }, icon('folder'), T('browse'))),
    h('div.card-help', helpText(T('game_folder_help'))),
    g.needs_update ? [h('div.card-head', h('div.card-title', T('update_folder'))),
      h('div.folder', h('div.folder-path', { title: g.update_dir || '' }, g.update_dir || '—'),
        h('button.btn', { onclick: () => chooseFolder('choose_update') }, icon('folder'), T('browse'))),
      h('div.card-help', helpText(T('update_folder_help')))] : null,
    h(`div.game-state.${g.level}`, icon(mark), h('div', g.message)));
}

// Help & setup: Check my setup (what needs a look first, the passed checks folded), the game's files and add-ons,
// the tools for a bug report.
function helpNew() {
  const dlc = dlcCard();
  // The add-on names (long): folded under the one-line summary.
  const lists = [...dlc.querySelectorAll('.dlc-list')];
  if (lists.length) {
    const fold = h('details.fold', h('summary', T('more')), lists);
    dlc.querySelector('.game-state > div').append(fold);
  }
  return [
    h('h2.section-title', T('health_nav')), healthNew(),
    h('h2.section-title', T('ui_game_files')), folderCardNew(), dlc,
    h('h2.section-title', T('ui_tools')),
    h('section.card', h('div.quick',
      h('button', { onclick: () => api().open('logs') }, icon('file'), T('open_logs')),
      h('button', { onclick: () => action('bug_report') }, icon('alert'), T('bug_report')),
      h('button', { onclick: () => action('benchmark') }, icon('bolt'), T('benchmark')),
      h('button', { onclick: () => api().open('saves') }, icon('save'), T('open_saves')),
      h('button', { onclick: () => api().open('shots') }, icon('image'), T('open_shots')))),
  ];
}

function healthNew() {
  const health = S.health;
  const [level, mark] = health && !ui.healthBusy ? HEALTH_LOOK[health.level] : ['', 'info'];
  const head = h('div.health-head',
    h(`div.game-state.grow${level ? `.${level}` : ''}`, ui.healthBusy || !health ? h('span.spinner') : icon(mark),
      h('div', ui.healthBusy || !health ? T('health_running') : health.summary)),
    h('button.btn', { disabled: ui.healthBusy, onclick: runHealth }, icon('reset'), T('health_again')));
  if (!health) return [head];
  const line = (item) => {
    const [cls, sign] = HEALTH_LOOK[item.status];
    return h(`div.check.${cls}`, icon(sign),
      h('div.check-body',
        h('div.check-title', item.title, h('span.check-status', item.status_label)),
        h('div.check-detail', item.detail),
        item.fix ? h('div.check-fix', h('b', T('health_fix_label')), ' ', item.fix) : null),
      item.action ? h('button.btn', { disabled: ui.healthBusy, onclick: () => healthAction(item.action) }, item.action_label) : null);
  };
  const open = health.items.filter(i => i.status !== 'ok');
  const passed = health.items.filter(i => i.status === 'ok');
  return [head,
    open.length ? h('section.card', open.map(line)) : null,
    passed.length ? h('details.card.fold-card',
      h('summary', icon('check'), h('span', fmt(T('ui_checks_passed'), { n: passed.length })),
        h('span.fold-names', passed.map(i => i.title).join(' · '))),
      passed.map(line)) : null];
}

// A section whose title only repeats its one setting's label (Graphics preset): the card shows the label once.
function dropEchoTitles(root) {
  root.querySelectorAll('.card').forEach(card => {
    const title = card.querySelector(':scope > .card-head .card-title');
    const rows = card.querySelectorAll(':scope > .row');
    if (title && rows.length === 1 && !card.querySelector(':scope > .card-head .card-sub')) {
      const label = rows[0].querySelector('.row-label');
      if (label && label.textContent.trim() === title.textContent.trim()) card.querySelector(':scope > .card-head').remove();
    }
  });
}

// -- keyboard and controller ---------------------------------------------------------------------------------

function focusables() {
  const root = document.querySelector('#modal-root .modal-back') || document;  // a dialog keeps the focus
  return [...root.querySelectorAll('button, select, input, [tabindex]:not([tabindex="-1"])')]
    .filter(el => !el.disabled && el.offsetParent !== null);
}

function stepSelect(sel, step) {
  for (let i = sel.selectedIndex + step; i >= 0 && i < sel.options.length; i += step) {
    if (!sel.options[i].disabled) {
      sel.selectedIndex = i;
      sel.dispatchEvent(new Event('change'));
      return;
    }
  }
}

// The nearest control in a direction (D-pad, left stick, arrow keys on the menu).
function moveFocus(dir) {
  const current = document.activeElement;
  const list = focusables();
  if (!list.length) return;
  if (!current || !list.includes(current)) {
    (list.find(el => el.classList.contains('active') && el.classList.contains('nav-item')) || list[0]).focus();
    return;
  }
  const r = current.getBoundingClientRect();
  const cx = r.left + r.width / 2, cy = r.top + r.height / 2;
  let best = null, bestScore = Infinity;
  for (const el of list) {
    if (el === current) continue;
    const q = el.getBoundingClientRect();
    const dx = q.left + q.width / 2 - cx, dy = q.top + q.height / 2 - cy;
    const along = dir === 'up' ? -dy : dir === 'down' ? dy : dir === 'left' ? -dx : dx;
    if (along <= 4) continue;
    const across = dir === 'up' || dir === 'down' ? Math.abs(dx) : Math.abs(dy);
    const score = along + across * 2.5;
    if (score < bestScore) { bestScore = score; best = el; }
  }
  if (best) {
    best.focus({ preventScroll: true });
    best.scrollIntoView({ block: 'nearest', inline: 'nearest' });
  }
}

function padDirection(dir) {
  document.body.classList.add('pad-nav');
  const el = document.activeElement;
  if (el && (dir === 'left' || dir === 'right') && !el.closest('.rail')) {
    if (el.tagName === 'SELECT') return stepSelect(el, dir === 'right' ? 1 : -1);
    if (el.type === 'range') {
      if (dir === 'right') el.stepUp(); else el.stepDown();
      el.dispatchEvent(new Event('input'));
      return;
    }
  }
  moveFocus(dir);
}

function padAccept() {
  document.body.classList.add('pad-nav');
  const el = document.activeElement;
  if (!el || el === document.body) return moveFocus('down');
  if (el.tagName === 'SELECT') return stepSelect(el, 1);
  el.click();
}

function padBack() {
  const back = document.querySelector('#modal-root .modal-back');
  if (back) { back.click(); return; }  // a dialog that may be dismissed closes (a locked one stays)
  if (ui.capturing) return endCapture();
  if (ui.page !== 'home') goPage('home', true);
}

function padPage(step) {
  const list = layoutNew().all;
  const at = Math.max(0, list.findIndex(p => p.id === ui.page));
  goPage(list[(at + step + list.length) % list.length].id, true);
}

const pad = { timer: null, prev: [], held: {} };

function padTick() {
  if (!isNewLook() || S.playing || ui.capturing || !document.hasFocus()) { pad.prev = []; pad.held = {}; return; }
  const pads = navigator.getGamepads ? [...navigator.getGamepads()].filter(Boolean) : [];
  const gp = pads.find(p => p.buttons.some(b => b.pressed) || p.axes.some(a => Math.abs(a) > 0.6)) || pads[0];
  if (!gp) return;
  const down = (i) => !!(gp.buttons[i] && gp.buttons[i].pressed);
  const ax = gp.axes || [];
  const now = performance.now();
  const repeat = (name, on) => {
    const held = pad.held[name];
    if (!on) { delete pad.held[name]; return false; }
    if (!held) { pad.held[name] = { next: now + 400 }; return true; }
    if (now >= held.next) { held.next = now + 130; return true; }
    return false;
  };
  const dirs = { up: down(12) || ax[1] < -0.6, down: down(13) || ax[1] > 0.6,
                 left: down(14) || ax[0] < -0.6, right: down(15) || ax[0] > 0.6 };
  for (const d of Object.keys(dirs)) if (repeat(d, dirs[d])) padDirection(d);
  const edge = (i) => down(i) && !pad.prev[i];
  if (edge(0)) padAccept();
  if (edge(1)) padBack();
  if (edge(4)) padPage(-1);
  if (edge(5)) padPage(1);
  if (edge(9)) { const button = document.querySelector('button[data-play]:not([disabled])'); if (button) button.click(); }
  pad.prev = gp.buttons.map(b => b.pressed);
}

window.addEventListener('gamepadconnected', () => {
  ui.padSeen = true;
  if (!pad.timer) pad.timer = setInterval(padTick, 50);
  const hint = document.querySelector('.pad-hint');
  if (hint) hint.hidden = false;
});

document.addEventListener('keydown', (e) => {
  if (!isNewLook() || ui.capturing) return;
  if (e.key === 'Escape' && document.querySelector('#modal-root .modal-back')) {
    document.querySelector('#modal-root .modal-back').click();
    return;
  }
  const el = document.activeElement;
  // Up / Down move along the menu; Right goes into the page.
  if (el && el.classList && el.classList.contains('nav-item')) {
    if (e.key === 'ArrowDown' || e.key === 'ArrowUp') {
      e.preventDefault();
      const items = [...document.querySelectorAll('.nav-item')];
      const next = items[(items.indexOf(el) + (e.key === 'ArrowDown' ? 1 : -1) + items.length) % items.length];
      next.focus();
    } else if (e.key === 'ArrowRight') {
      e.preventDefault();
      const first = focusables().find(x => document.querySelector('.scroll').contains(x));
      if (first) first.focus();
    }
  }
});
document.addEventListener('mousedown', () => document.body.classList.remove('pad-nav'), true);

// A dialog takes the focus on its main button (Enter / A answers it).
new MutationObserver(() => {
  if (!isNewLook()) return;
  const modal = document.querySelector('#modal-root .modal');
  if (modal && !modal.contains(document.activeElement)) {
    const button = modal.querySelector('.btn.primary') || modal.querySelector('button');
    if (button) button.focus();
  }
}).observe(document.getElementById('modal-root'), { childList: true });
