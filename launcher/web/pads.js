// Controller pictures (img/pads/*.svg, drawn by scripts/pad_art.py) for the Controller page. Any
// look can use it: OwlPads.element(kind) gives the picture, OwlPads.highlight(box, buttons) lights
// buttons by their SDL name (the pad map's), OwlPads.buttonsFor(action, ...) names the buttons an
// action is on. The pictures and the id table come from kzsf_pads.page_script (window.KZ_PADS).
const OwlPads = (() => {
  const D = window.KZ_PADS || { svgs: {}, ids: {}, names: {}, vendors: {}, hints: [] };

  // Chromium's Gamepad API id: "DualSense Wireless Controller (STANDARD GAMEPAD Vendor: 054c Product: 0ce6)".
  function kindFromGamepadId(id) {
    const m = /Vendor:\s*([0-9a-f]{4})\s*Product:\s*([0-9a-f]{4})/i.exec(id || '');
    if (m) {
      const vendor = m[1].toLowerCase(), product = m[2].toLowerCase();
      if (D.ids[`${vendor}:${product}`]) return D.ids[`${vendor}:${product}`];
      if (vendor === '28de' && product === '11ff') return 'xbox';  // Steam Input's virtual pad
      if (D.vendors[vendor]) return D.vendors[vendor];
    }
    const low = (id || '').toLowerCase();
    for (const [hint, kind] of D.hints) if (low.includes(hint)) return kind;
    return id ? 'generic' : null;
  }

  function browserPads() {
    try {
      return Array.from(navigator.getGamepads ? navigator.getGamepads() : []).filter(Boolean)
        .map(g => kindFromGamepadId(g.id)).filter(Boolean);
    } catch (e) { return []; }
  }

  // Actions that are not on the pad map: the triggers and the left stick are fixed (runtime_pad.c),
  // and the touchpad of a DualShock 4 / DualSense reaches the game itself.
  const FIXED = { l2: ['lefttrigger'], r2: ['righttrigger'], move_forward: ['leftstick'], move_back: ['leftstick'],
                  move_left: ['leftstick'], move_right: ['leftstick'] };
  const TOUCH = new Set(['touchpad_left', 'touchpad_right', 'swipe_up', 'swipe_down', 'swipe_left', 'swipe_right']);

  // The SDL buttons pressing an action on this pad: its pad map value ('' unbound), then fixed ones.
  function buttonsFor(action, padButton, kind) {
    const out = [...(FIXED[action] || [])];
    if (padButton) out.push(padButton);
    if (TOUCH.has(action) && (kind === 'ds4' || kind === 'dualsense')) out.push('touchpad');
    return out;
  }

  function element(kind) {
    const box = document.createElement('div');
    box.className = 'padpic';
    box.dataset.pad = D.svgs[kind] ? kind : 'generic';
    box.innerHTML = D.svgs[kind] || D.svgs.generic || '';
    return box;
  }

  function highlight(box, buttons) {
    if (!box) return;
    box.querySelectorAll('.btn.hl').forEach(e => e.classList.remove('hl'));
    for (const name of buttons || []) {
      const e = box.querySelector(`#btn-${name}`);
      if (e) e.classList.add('hl');
    }
  }

  return { kinds: Object.keys(D.names), names: D.names, has: kind => !!D.svgs[kind], kindFromGamepadId,
           browserPads, buttonsFor, element, highlight };
})();
window.OwlPads = OwlPads;
