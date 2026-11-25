'use strict';
(() => {
  const $ = id => document.getElementById(id);
  let state = {app: 'home', popup: false};
  let slotFrame;
  const host = window.chrome && window.chrome.webview;
  const post = (type, fields = {}) => { if (host) host.postMessage({type, ...fields}); };
  function setSnapIcon(name) {
    const btn = $('snap');
    if (!btn) return;
    const oldSvg = btn.querySelector('svg');
    const tpl = $(name);
    if (oldSvg && tpl) oldSvg.replaceWith(tpl.content.cloneNode(true));
  }
  function setSnapState(st) {
    if (st === 'snapping') setSnapIcon('icon-snapping');
    else if (st === 'done') setSnapIcon('icon-check');
    else if (st === 'failed') setSnapIcon('icon-failed');
    else setSnapIcon('icon-camera');
  }
  function slot() {
    cancelAnimationFrame(slotFrame);
    slotFrame = requestAnimationFrame(() => {
      const target = state.popup ? $('popup-slot') : $(state.app)?.querySelector('.content-slot');
      if (!target) return;
      const r = target.getBoundingClientRect(), d = window.devicePixelRatio;
      post('slot', {app: state.app, popup: state.popup, x: Math.round(r.x*d), y: Math.round(r.y*d), w: Math.round(r.width*d), h: Math.max(0,Math.round(r.height*d))});
    });
  }
  function apply(next) {
    state = next;
    if (state.palette) {
      const root = document.documentElement;
      root.dataset.appearance = String(state.appearance >= 2 ? 2 : state.appearance);
      root.style.colorScheme = state.palette.light ? 'light' : 'dark';
      for (const key of ['background','surface','raised','text','muted','border']) {
        root.style.setProperty(`--theme-${key}`, state.palette[key]);
      }

    }
    for (const app of ['home','chatgpt','lab','lm','hardware']) $(app).hidden = app !== state.app;
    window.dispatchEvent(new CustomEvent('cronq-app-state', {detail:state}));
    if(state.app==='lab'&&!$('lab-frame').getAttribute('src'))$('lab-frame').src='lab.html';
    labMessage({type:'theme',light:!!state.palette?.light});
    $('mode').disabled=state.app==='lab';
    $('mode').className = `nav-pill ${state.mode === 'overlay' ? (state.mirror ? 'pill-mirror' : state.shared ? 'pill-shared' : 'pill-overlay') : 'pill-normal'}`;
    $('mode').setAttribute('aria-label', state.mode === 'overlay' ?
      (state.mirror ? 'Typing: main window + overlay mirror (Alt+M to return)' :
       state.shared ? 'Typing: overlay and normal app (Alt+M to mirror)' :
       'Typing: overlay only (Alt+M to mirror)') :
      'Typing: normal app (Alt+M to type in overlay)');
    $('mode').setAttribute('aria-pressed', String(state.mode === 'overlay'));
    $('ghost-pill').className = `nav-pill ${state.ghost ? 'pill-ghost' : 'pill-solid'}`;
    $('ghost-pill').setAttribute('aria-label', state.ghost ? 'Ghost' : 'Solid');
    $('ghost-pill').setAttribute('aria-pressed', String(!!state.ghost));
    $('grab').hidden = state.grab !== 'failed';
    $('back').disabled = state.app === 'home';
    for (const b of document.querySelectorAll('.bottom-nav [data-app]')) b.classList.toggle('nav-selected', b.dataset.app === state.app);
    $('popup').hidden = !state.popup;
    slot();
  }
  if (host) host.addEventListener('message', e => {
    const m = e.data;
    if (!m || typeof m !== 'object') return;
    if (m.type === 'state') apply(m);
    else if (m.type === 'lab-back') labMessage({type:'back'});
    else if(m.type==='lab-paste-result')labMessage({type:'paste-result',requestId:m.requestId,ok:m.ok,text:m.text});
    else if(m.type==='lab-clipboard-action')labMessage({type:'clipboard-action',action:m.action});
    else if (m.type === 'lab-copy-result') labMessage({type:'copy-result',requestId:m.requestId,ok:m.ok});
    else if (m.type === 'snap-state') setSnapState(m.state);
  });
  for (const b of document.querySelectorAll('[data-app]')) {
    b.setAttribute('aria-label', b.textContent.trim());
    b.addEventListener('click', () => post('nav', {app: b.dataset.app}));
  }
  const labMessage = message => {
    const frame=$('lab-frame');
    if(frame.contentWindow)frame.contentWindow.postMessage({scope:'cronq-lab',...message},location.protocol==='file:'||location.origin==='null'?'*':location.origin);
  };
  window.addEventListener('message',event=>{
    if(event.source!==$('lab-frame').contentWindow || (location.protocol==='file:'?event.origin!=='null':event.origin!==location.origin))return;
    const m=event.data;
    if(!m||m.scope!=='cronq-lab')return;
    if(m.type==='copy'&&state.app==='lab'&&typeof m.text==='string'&&m.text.length<=1048576)
      post('copy',{text:m.text,requestId:m.requestId});
    else if(m.type==='paste'&&state.app==='lab')post('lab-paste',{requestId:m.requestId});
    else if(m.type==='search-typing'&&state.app==='lab')post('lab-search-typing',{active:m.active===true});
    else if(m.type==='home'&&state.app==='lab')post('nav',{app:'home'});
    else if(m.type==='ready')labMessage({type:'theme',light:!!state.palette?.light});
  });
  $('hardware-entry').addEventListener('dblclick', e => {
    if (e.button === 0 && state.app === 'home') post('nav', {app:'hardware'});
  });
  $('hardware-entry').addEventListener('click', e => {
    if (e.detail === 0 && state.app === 'home') post('nav', {app:'hardware'});
  });
  $('lab-entry').addEventListener('dblclick',e=>{if(e.button===0&&state.app==='home'){e.preventDefault();post('nav',{app:'lab'});}});
  $('lm-entry').addEventListener('dblclick',e=>{if(e.button===0&&state.app==='home'){e.preventDefault();post('nav',{app:'lm'});}});
  $('recovery').addEventListener('dblclick', e => {
    if (e.button === 0 && state.app === 'home') {
      e.preventDefault(); post('nav', {app:'chatgpt'});
    }
  });
  for (const b of document.querySelectorAll('[data-action]')) b.addEventListener('click', () => post(b.dataset.action));
  for (const b of document.querySelectorAll('[data-pill]')) b.addEventListener('click', () => post('pill', {which: b.dataset.pill}));
  for (const b of document.querySelectorAll('[data-window]')) b.addEventListener('click', () => post('window', {action: b.dataset.window}));
  $('popup-close').addEventListener('click', () => post('popup-close'));
  $('handle').addEventListener('mousedown', e => { if (e.button === 0) { e.preventDefault(); post('drag', {kind:'move'}); } });
  $('handle').addEventListener('dblclick', () => post('dblclick-handle'));
  for (const edge of document.querySelectorAll('[data-edges]')) edge.addEventListener('mousedown', e => {
    if (e.button === 0) {e.preventDefault(); post('drag', {kind:'resize', edges:Number(edge.dataset.edges)});}
  });
  new ResizeObserver(slot).observe($('viewport'));
  window.addEventListener('resize', slot);
  post('ready');
})();
