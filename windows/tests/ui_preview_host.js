// Browser-only mock of the native bridge for visual QA. Never shipped in ui/.
(() => {
  const listeners = [];
  const dark = {light:false, background:'#111111', surface:'#222222', raised:'#333333', text:'#ffffff', muted:'#a0a0a0', border:'#444444'};
  const light = {light:true, background:'#ffffff', surface:'#eeeeee', raised:'#dddddd', text:'#000000', muted:'#555555', border:'#cccccc'};
  const state = {type:'state', mode:'normal', ghost:false, grab:'none', app:'home', opacity:1, width:360, height:280, canBack:false, popup:false, scale:1, appearance:0};
  function send(message) { for (const listener of listeners) listener({data:message}); }
  window.__previewEmit = send;
  const push = () => {
    state.height = state.app === 'home' ? 280 : 640;
    send({...state,palette:[1,2].includes(state.appearance) ? light : dark});
  };
  window.__previewState = next => { Object.assign(state,next); push(); };
  window.__previewEvents = [];
  window.chrome = window.chrome || {};
  window.chrome.webview = {
    addEventListener: (_, fn) => { listeners.push(fn); },
    postMessage: m => {
      window.__previewEvents.push(m);
      document.documentElement.dataset.lastMessage = JSON.stringify(m);
      if (m.type === 'ready') push();
      else if (m.type === 'nav') {state.app = m.app; push();}
      else if (m.type === 'appearance') {state.appearance = m.mode; push();}
      else if(m.type==='lab-paste')send({type:'lab-paste-result',requestId:m.requestId,ok:true,text:window.__clipboardText||window.__lastCopiedText||''});
      else if(m.type==='copy'){window.__lastCopiedText=m.text;send({type:'lab-copy-result',requestId:m.requestId,ok:true});}
      else if(m.type==='lm-paste')send({type:'lm-paste-result',requestId:m.requestId,ok:true,text:window.__clipboardText||''});
      else if(m.type==='lm-copy'){window.__lastCopiedText=m.text;send({type:'lm-copy-result',requestId:m.requestId,ok:true});}
      else if(m.type==='lm-browse')send({type:'lm-browse-result',path:'C:\\Models\\browsed-model.gguf'});
      else if (m.type === 'back') {state.app = 'home'; push();}
      else if (m.type === 'pill') { if (m.which === 'mode') state.mode = state.mode === 'normal' ? 'overlay' : 'normal'; else state.ghost = !state.ghost; push(); }
      else if (m.type === 'reset') {state.app = 'home'; state.mode = 'normal'; state.ghost = false; push();send({type:'toast',text:'Cronq reset to new state'});}
      else if (m.type === 'snap') send({type:'snap-state',state:'done'});
    }
  };
})();
