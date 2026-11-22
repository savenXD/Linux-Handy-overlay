'use strict';
(()=>{
const $=id=>document.getElementById(id), data=JSON.parse($('lab-data').textContent);
let active=null, relevant=false, requestId=0, savedScroll={};
const pending=new Map();
const pasteRequests=new Map();
const icon=path=>`<svg viewBox="0 0 24 24" width="15" height="15" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true" focusable="false">${path}</svg>`;
const copyIcon=icon('<rect x="8" y="8" width="12" height="13" rx="2"/><path d="M16 8V5a2 2 0 0 0-2-2H5a2 2 0 0 0-2 2v9a2 2 0 0 0 2 2h3"/>');
const send=message=>{
  message.scope='cronq-lab';
  if(window.webkit?.messageHandlers?.lab){window.webkit.messageHandlers.lab.postMessage(message);return true;}
  if(parent!==window){parent.postMessage(message,location.protocol==='file:'||location.origin==='null'?'*':location.origin);return true;}
  return false;
};
function status(text){$('copy-status').textContent=text;}
function copy(text,button=null,cut=null){
  if(button)clearTimeout(button._feedbackTimer);
  const id=++requestId;pending.set(id,{button,cut});if(button)button.disabled=true;
  const timer=setTimeout(()=>finishCopy(id,false),2500);pending.get(id).timer=timer;
  if(!send({type:'copy',text,requestId:id})){
    // Standalone browser preview only. Installed overlays use their native clipboard bridge.
    const area=document.createElement('textarea');area.value=text;area.style.cssText='position:fixed;left:-9999px';
    document.body.append(area);area.select();let ok=false;try{ok=document.execCommand('copy');}catch(_){}area.remove();finishCopy(id,ok);
  }
}
function finishCopy(id,ok){
 const item=pending.get(id);if(!item)return;pending.delete(id);clearTimeout(item.timer);
 const {button,cut}=item;if(button)button.disabled=false;
 if(ok&&cut&&cut.editor.value===cut.value){cut.editor.setRangeText('',cut.start,cut.end,'end');cut.editor.dispatchEvent(new Event('input',{bubbles:true}));}
 status(ok?'Copied to clipboard.':'Copy failed. Try again.');
 if(!button)return;
 if(!button._copyMarkup){button._copyMarkup=button.innerHTML;button._copyLabel=button.getAttribute('aria-label');}
 const markup=button._copyMarkup,label=button._copyLabel;
 button.dataset.copyState=ok?'success':'error';
 button.innerHTML=button.classList.contains('copy-cell')?icon(ok?'<path d="m5 12 4 4L19 6"/>':'<path d="m6 6 12 12M18 6 6 18"/>'):(ok?'Copied ✓':'Try again');
 button.setAttribute('aria-label',ok?'Copied':label+' — try again');
 button._feedbackTimer=setTimeout(()=>{button.innerHTML=markup;button.setAttribute('aria-label',label);delete button.dataset.copyState;},1400);
}
function remember(){if(active)savedScroll[active.id]=window.scrollY;try{sessionStorage.setItem('lab-scroll-by-problem',JSON.stringify(savedScroll));}catch(_){} }
function showLibrary(){remember();active=null;$('notebook').hidden=true;$('library').hidden=false;window.scrollTo(0,0);send({type:'view',detail:false});}
function renderNotebook(){
 const cells=$('cells');cells.replaceChildren();
 active.cells.forEach((cell,index)=>{
  if(relevant&&index!==0&&!cell.solution)return;
  const article=document.createElement('article');article.className='cell';article.dataset.cell=String(index+1);
  const heading=document.createElement('div');heading.className='cell-heading';
  const label=document.createElement('div');label.className='cell-label';label.textContent=`Cell ${index+1}`;
  const kind=document.createElement('span');kind.className='cell-kind';kind.textContent=cell.type==='code'?'Python':'Problem statement';label.append(kind);
  if(cell.solution){const badge=document.createElement('span');badge.className='solution-label';badge.textContent='Solution added here';label.append(badge);}
  const actions=document.createElement('div');actions.className='cell-actions';
  const source=cell.solved;
  if(cell.solution){const button=document.createElement('button');button.className='small-button copy-solution';button.textContent='Copy solution';button.setAttribute('aria-label',`Copy solution for cell ${index+1}`);button.onclick=()=>copy(cell.solution,button);actions.append(button);}
  const button=document.createElement('button');button.className='small-button copy-cell';button.innerHTML=copyIcon;button.setAttribute('aria-label',`Copy cell ${index+1}`);button.onclick=()=>copy(source,button);actions.append(button);
  heading.append(label,actions);article.append(heading);
  const content=document.createElement('div');
  if(cell.type==='markdown'){content.className='markdown';content.innerHTML=cell.html;}
  else{content.className='code-scroll';const pre=document.createElement('pre');pre.className='code-block';const code=document.createElement('code');code.innerHTML=cell.solvedHtml;pre.append(code);content.append(pre);}
  article.append(content);cells.append(article);
 });
 $('relevant').setAttribute('aria-checked',String(relevant));
 $('problem-id').textContent=`${active.id} · ${cells.children.length} ${relevant?'relevant ':''}cells`;
}
function openProblem(problem){
 send({type:'search-typing',active:false});active=problem;$('library').hidden=true;$('notebook').hidden=false;$('problem-title').textContent=problem.title;
 $('problem-number').textContent=`Problem ${String(data.indexOf(problem)+1).padStart(2,'0')} / ${data.length}`;
 $('problem-note').textContent=problem.note||'';$('problem-note').hidden=!problem.note;
 renderNotebook();window.scrollTo(0,savedScroll[problem.id]||0);send({type:'view',detail:true});
}
const search=window.LabSearch.create(data);
let searchTimer;
function renderSearch(){
 clearTimeout(searchTimer);
 const query=$('problem-search').value;
 const mode=document.querySelector('input[name="search-mode"]:checked').value;
 const matches=search(query,mode);
 $('problem-grid').replaceChildren();
 for(const {problem,index} of matches){
  const button=document.createElement('button');button.className='problem ready';
  const number=document.createElement('span');number.className='problem-number';number.textContent=String(index+1).padStart(2,'0');
  const title=document.createElement('span');title.className='problem-title';title.textContent=problem.title;
  const meta=document.createElement('span');meta.className='problem-meta';meta.textContent=problem.tags.join(' · ');
  button.append(number,title,meta);button.onclick=()=>openProblem(problem);$('problem-grid').append(button);
 }
 $('search-status').textContent=query.trim()?`${matches.length} ${mode==='semantic'?'similar problems':'matching problems'}`:`All ${data.length} problems`;
 $('empty-search').hidden=matches.length!==0;
 $('search-help').textContent=mode==='keyword'?'Exact phrase matching; ignores case and spacing.':'Matches related descriptions, concepts, and code. Entirely offline.';
}
$('problem-search').addEventListener('input',()=>{clearTimeout(searchTimer);searchTimer=setTimeout(renderSearch,100);});
function updateTyping(){
 const editing=!$('library').hidden&&document.activeElement===$('problem-search');
 const selecting=!!String(window.getSelection()).trim();
 send({type:'search-typing',active:editing||selecting});
}
$('problem-search').addEventListener('focus',updateTyping);
$('problem-search').addEventListener('blur',()=>setTimeout(updateTyping,0));
document.addEventListener('selectionchange',updateTyping);
document.addEventListener('pointerup',updateTyping);
document.addEventListener('keydown',event=>{
 if(event.key==='Escape'){
  document.activeElement?.blur();window.getSelection()?.removeAllRanges();updateTyping();return;
 }
 if((event.ctrlKey||event.metaKey)&&!event.altKey&&['a','c','v','x'].includes(event.key.toLowerCase())&&(window.webkit?.messageHandlers?.lab||parent!==window)){
  event.preventDefault();clipboard({a:'selectAll',c:'copy',v:'paste',x:'cut'}[event.key.toLowerCase()]);
 }
});
function pasteResult(id,ok,text){
 const state=pasteRequests.get(id);if(!state)return;pasteRequests.delete(id);clearTimeout(state.timer);
 if(!ok){status('Clipboard has no text to paste.');return;}
 if($('library').hidden||document.activeElement!==state.editor||state.editor.value!==state.value)return;
 state.editor.setRangeText(text,state.start,state.end,'end');
 state.editor.dispatchEvent(new Event('input',{bubbles:true}));status('Pasted from clipboard.');
}
function clipboard(action){
 const editor=$('problem-search'),editing=!$('library').hidden&&document.activeElement===editor;
 if(action==='paste'){
  if(!editing)return;
  const id=++requestId;
  pasteRequests.set(id,{editor,value:editor.value,start:editor.selectionStart,end:editor.selectionEnd,timer:setTimeout(()=>pasteResult(id,false,''),5000)});
  if(!send({type:'paste',requestId:id})){
   if(navigator.clipboard?.readText)navigator.clipboard.readText().then(text=>pasteResult(id,true,text),()=>pasteResult(id,false,''));
   else pasteResult(id,false,'');
  }
 }else if(action==='selectAll'){
  if(editing)editor.select();
 }else{
  const text=editing?editor.value.slice(editor.selectionStart,editor.selectionEnd):String(window.getSelection());
  if(text)copy(text,null,action==='cut'&&editing?{editor,value:editor.value,start:editor.selectionStart,end:editor.selectionEnd}:null);
 }
}
$('paste-search').addEventListener('pointerdown',event=>event.preventDefault());
$('paste-search').onclick=()=>{$('problem-search').focus();clipboard('paste');};
document.querySelectorAll('input[name="search-mode"]').forEach(button=>button.addEventListener('change',renderSearch));
$('clear-search').onclick=()=>{$('problem-search').value='';renderSearch();$('problem-search').focus();};
renderSearch();
$('all-problems').onclick=showLibrary;
$('relevant').onclick=()=>{relevant=!relevant;renderNotebook();window.scrollTo(0,0);};
window.addEventListener('pagehide',remember);
try{savedScroll=JSON.parse(sessionStorage.getItem('lab-scroll-by-problem')||'{}');if(!savedScroll||typeof savedScroll!=='object')savedScroll={};}catch(_){}
window.Lab={copyResult:finishCopy,pasteResult,clipboard,back:()=>{if(active)showLibrary();else{send({type:'search-typing',active:false});send({type:'home'});}},theme:light=>{document.documentElement.dataset.light=String(!!light);}};
window.addEventListener('message',event=>{
 if(event.source!==parent)return;
 if(location.protocol!=='file:'&&event.origin!==location.origin)return;
 const m=event.data;if(!m||m.scope!=='cronq-lab')return;
 if(m.type==='copy-result')finishCopy(m.requestId,m.ok===true);
 else if(m.type==='paste-result')pasteResult(m.requestId,m.ok===true,m.text||'');
 else if(m.type==='clipboard-action')clipboard(m.action);
 else if(m.type==='back')window.Lab.back();
 else if(m.type==='theme')window.Lab.theme(m.light);
});
send({type:'ready'});
})();
