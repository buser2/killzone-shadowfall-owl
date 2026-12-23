// The new look's pages (app2.js), made from the pages kzsf_web.py describes (state.pages). Pure: no page, no
// calls; tests/test_launcher_look.py runs it with Node on the real pages. The rule: every item of every page
// appears exactly once in the new look, with the same item object (same key, same calls); only where it sits
// changes. Sections are found by the keys they hold, not by their titles (those are translated).
'use strict';

function owlLayout(pages, T) {
  T = T || ((key) => key);
  const src = {};
  for (const p of pages) src[p.id] = p;
  const has = (sec, ...keys) => (sec.items || []).some(i => keys.includes(i.key) || keys.includes(i.type));
  const sections = (id) => (src[id] && src[id].sections) || [];

  // Graphics: everything but the video memory, which moves to Performance.
  const vram = sections('graphics').find(s => has(s, 'vram_budget'));
  // Advanced: the game's language and sound go to Display & sound; the shader switches, the shader list and the
  // shader cache to Performance; the rest (rarely needed) stays.
  const game = sections('advanced').find(s => has(s, 'game_language'));
  const shaders = sections('advanced').find(s => has(s, 'precompile'));
  const maint = sections('advanced').find(s => has(s, 'shader_share', 'cache'));
  // Storage (where the shader cache and the saves live, kzsf_paths.py): next to the cache, on Performance.
  const storage = sections('advanced').find(s => has(s, 'paths'));
  const shareItems = maint ? maint.items.filter(i => i.key === 'shader_share' || i.type === 'cache') : [];
  const maintRest = maint ? maint.items.filter(i => !shareItems.includes(i)) : [];
  const moved = new Set([game, shaders, maint, storage].filter(Boolean));

  const page = (id, extra) => src[id] ? { ...src[id], ...extra } : null;
  const perfSections = [];
  if (vram) perfSections.push(vram);
  if (shaders || shareItems.length) {
    perfSections.push({ ...(shaders || { title: T('sec_shaders') }), items: [...((shaders && shaders.items) || []), ...shareItems] });
  }
  if (storage) perfSections.push(storage);
  const advancedSections = sections('advanced').filter(s => !moved.has(s));
  if (maint && maintRest.length) advancedSections.push({ ...maint, items: maintRest });

  const primary = [
    page('home', { title: T('ui_nav_play'), icon: 'play' }),
    page('graphics', { desc: T('ui_desc_graphics'), sections: sections('graphics').filter(s => s !== vram) }),
    page('display', { title: T('ui_nav_display'), desc: T('ui_desc_display'),
      sections: [...sections('display'), ...(game ? [{ ...game, title: T('ui_sec_sound_lang') }] : [])] }),
    page('controls', { desc: T('ui_desc_controls') }),
    perfSections.length ? { id: 'performance', icon: 'gauge', title: T('ui_nav_perf'), desc: T('ui_desc_performance'),
      sections: perfSections, note: src.graphics && src.graphics.note } : null,
    page('health', { title: T('ui_nav_help'), icon: 'help', desc: T('ui_desc_health') }),
  ].filter(Boolean);
  const more = [
    page('trophies'), page('online'), page('cheats'),
    page('advanced', { desc: T('ui_desc_advanced'), sections: advancedSections }),
  ].filter(Boolean);
  // A page this file does not know yet (a later version of kzsf_web.py) still shows, under More.
  const known = new Set(['home', 'graphics', 'display', 'controls', 'health', 'trophies', 'online', 'cheats', 'advanced']);
  for (const p of pages) if (!known.has(p.id)) more.push(p);
  return { primary, more, all: [...primary, ...more] };
}

// Every item of `pages` (the objects themselves) and how many times the layout shows it: the test wants 1 each.
function owlLayoutCount(pages, layout) {
  const items = (page) => {
    const out = [];
    const walk = (secs) => { for (const s of secs || []) { if (s.items) out.push(...s.items); if (s.groups) out.push(s); } };
    walk(page.sections);
    for (const tab of page.tabs || []) walk(tab.sections);
    return out;
  };
  const counts = new Map();
  for (const p of pages) for (const i of items(p)) counts.set(i, 0);
  for (const p of layout.all) for (const i of items(p)) counts.set(i, (counts.get(i) || 0) + 1);
  return [...counts.entries()].map(([item, n]) => ({ key: item.key || item.type || (item.groups ? 'keys/pads' : '?'),
    label: item.label || '', n }));
}

if (typeof module !== 'undefined') module.exports = { owlLayout, owlLayoutCount };
