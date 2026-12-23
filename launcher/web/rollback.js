// "Go back to OWL 1.2.0" (launcher/kzsf_rollback.py): the dialogs, in both launcher looks. app.js calls
// owlRollback() from the Advanced button (action 'rollback') and owlRollbackEvent() for the 'rollback' events.
// Nothing is downloaded before the click on "Download and install" in the second dialog.
'use strict';

async function owlRollback() {
  const info = await api().rollback_info();
  if (!info) return;
  if (info.error) return message(info.error);
  if (!await modal(info.text, [{ label: T('rb_cancel'), value: false }, { label: T('rb_next'), value: true, primary: true }])) return;
  const how = await modal(info.confirm, [{ label: T('rb_cancel'), value: null }, { label: T('rb_have_zip'), value: 'zip' },
    { label: T('rb_download'), value: 'download', primary: true }]);
  if (!how) return;
  const r = await api().rollback_start(how === 'zip');
  if (!r || !r.started) {
    if (r && r.error) message(r.error);
    return;
  }
  owlRollbackProgress(r.text || '…', 0);
}

// The progress box: locked (no click outside closes it), with Cancel.
function owlRollbackProgress(text, pct) {
  const root = document.getElementById('modal-root');
  let box = root.querySelector('.rollback-progress');
  if (!box) {
    box = h('div.modal.rollback-progress', h('p.rb-text', ''), h('div.progress', h('div.progress-bar', { style: 'width:0%' })),
      h('div.buttons', h('button.btn', { onclick: () => api().rollback_cancel() }, T('rb_cancel'))));
    root.replaceChildren(h('div.modal-back', box));
  }
  box.querySelector('.rb-text').textContent = text;
  const bar = box.querySelector('.progress');
  bar.style.visibility = pct === null || pct === undefined ? 'hidden' : 'visible';
  if (pct !== null && pct !== undefined) bar.firstChild.style.width = `${pct}%`;
}

async function owlRollbackEvent(data) {
  if (!data) return;
  if (data.text !== undefined && !data.done && !data.error && !data.cancelled) return owlRollbackProgress(data.text, data.pct);
  document.getElementById('modal-root').replaceChildren();
  if (data.done) {
    const choice = await modal(data.done, [{ label: T('rb_close'), value: false }, { label: T('rb_open'), value: true, primary: true }]);
    if (choice) api().rollback_open('folder');
  } else if (data.error) {
    const buttons = [{ label: T('rb_close'), value: false }];
    if (data.manual) buttons.push({ label: T('rb_page'), value: true, primary: true });
    if (await modal(data.error, buttons)) api().rollback_open('page');
  } else if (data.cancelled) {
    message(data.cancelled);
  }
}
