'use strict';
(() => {
  const $ = id => document.getElementById(id);
  const root = $('lm'), editor = $('prompt-textarea'), main = $('lm-main');
  const host = window.chrome?.webview;
  const post = (type, fields = {}) => host?.postMessage({type, ...fields});
  const encoder = new TextEncoder();
  const MAX_TEXT = 1048576, MAX_HISTORY = 4 * 1048576;
  const STORAGE = 'cronq-lm-chat-v1', DRAFT = 'cronq-lm-draft-v1';
  const PROMPTS = 'cronq-lm-prompts-v1';
  const notebookPrompt = `Read all seven cells. Complete only Cells 4 and 5.

Use Cell 1 for the requirements and Cells 6–7 to see how your code
will be used. Fill in the unfinished parts of Cells 4 and 5 and
preserve the surrounding code.

Think hard before answering. Dry-run one typical input by hand.
Check that the result matches Cell 1 and that the existing driver
can call your code. Fix any mismatch you find.

Return exactly two Python code blocks: the complete Cell 4 first,
then the complete Cell 5. No explanations or dry-run notes.
Your goal is to correctly complete the cell 4 and 5 code to ensure that the entire notebook runs correctly and fulfils the purpose mentioned in cell 1`;
  let savedPrompts = [];
  let state = {phase:'missing', model:false, running:false, busy:false, context:4096, downloaded:0, total:986048800, speed:0};
  let shownError;
  let messages = [], active = null, nextRequest = 0, clipboardId = 0;
  let visible = false, stick = true, paintFrame = 0, draftTimer = 0;
  let measuredDraft, measuredWidth, measuredHeight, hasDraft = false;
  const clipboardRequests = new Map();
  const bytes = text => encoder.encode(text).length;
  const mb = count => (count / 1000000).toFixed(1) + ' MB';
  const feedback = text => { $('lm-feedback').textContent = text; $('lm-feedback').hidden = !text; };
  function save() {
    try { localStorage.setItem(STORAGE, JSON.stringify(messages.map(({role,content}) => ({role,content})))); }
    catch { feedback('This chat is kept for this session, but could not be saved on this PC. Copy any text you want to keep.'); }
  }
  function saveDraft() {
    clearTimeout(draftTimer);
    draftTimer = setTimeout(() => { try { localStorage.setItem(DRAFT, editor.value); } catch {} }, 300);
  }
  try {
    const saved = localStorage.getItem(STORAGE);
    if (saved && bytes(saved) <= MAX_HISTORY) {
      const value = JSON.parse(saved);
      if (Array.isArray(value) && value.length <= 256 && value.every(m => m && ['user','assistant'].includes(m.role) && typeof m.content === 'string')) messages = value;
    }
    const draft = localStorage.getItem(DRAFT);
    if (draft && bytes(draft) <= MAX_TEXT) editor.value = draft;
  } catch {}

  function copy(text, button, after) {
    const id = clipboardId = clipboardId % 99999 + 1;
    clipboardRequests.set(id, {button, after});
    post('lm-copy', {text, requestId:id});
    setTimeout(() => {
      if (clipboardRequests.delete(id)) feedback('Clipboard unavailable. Try copying again.');
    }, 5000);
  }
  function copyButton(text) {
    const button = document.createElement('button');
    button.type = 'button'; button.className = 'lm-text-button'; button.textContent = 'Copy';
    button.addEventListener('click', () => copy(typeof text === 'function' ? text() : text, button));
    return button;
  }
  function promptFeedback(text) {
    $('lm-prompt-feedback').textContent = text;
    $('lm-prompt-feedback').hidden = !text;
  }
  try {
    const stored = JSON.parse(localStorage.getItem(PROMPTS) || '[]');
    if (Array.isArray(stored)) savedPrompts = stored.filter(prompt =>
      typeof prompt?.name === 'string' && typeof prompt?.body === 'string');
  } catch {}
  function renderPrompts() {
    const list = $('lm-prompt-list');
    list.replaceChildren();
    for (const {name, body} of [{name:'Complete notebook cells 4 and 5',body:notebookPrompt}, ...savedPrompts]) {
      const row = document.createElement('div');
      row.className = 'lm-prompt-item lm-prompt-row';
      const details = document.createElement('details');
      const title = document.createElement('summary');
      title.textContent = name;
      const preview = document.createElement('pre');
      preview.textContent = body;
      details.append(title,preview);
      const button = copyButton(body);
      button.setAttribute('aria-label', 'Copy ' + name);
      row.append(details,button);
      list.append(row);
    }
  }
  function inline(parent, text) {
    // Render a small, safe Markdown subset. Model output never becomes HTML.
    const parts = text.split(/(`[^`\n]+`|\*\*[^*\n]+\*\*)/g);
    for (const part of parts) {
      if (part.startsWith('`') && part.endsWith('`') && part.length > 2) {
        const code = document.createElement('code'); code.textContent = part.slice(1,-1); parent.append(code);
      } else if (part.startsWith('**') && part.endsWith('**') && part.length > 4) {
        const strong = document.createElement('strong'); strong.textContent = part.slice(2,-2); parent.append(strong);
      } else parent.append(document.createTextNode(part));
    }
  }
  function renderText(body, text, role) {
    body.replaceChildren();
    if (text.length > 12000) {
      const preview = document.createElement('p'); preview.textContent = text.slice(0,700) + '…';
      const details = document.createElement('details'), summary = document.createElement('summary');
      summary.textContent = `Show full message · ${text.length.toLocaleString()} characters`;
      details.append(summary);
      details.addEventListener('toggle', () => {
        if (details.open && details.childElementCount === 1) {
          const pre = document.createElement('pre'); pre.className = 'lm-long-text'; pre.textContent = text; details.append(pre);
        }
      });
      body.append(preview,details); return;
    }
    if (role === 'user') {
      if (text.startsWith('```') && text.endsWith('```')) {
        const inner = text.slice(3, -3).replace(/^[a-z]*\n/, '');
        const pre = document.createElement('pre'); pre.className = 'lm-user-code'; pre.textContent = inner;
        body.append(pre); return;
      }
      const p = document.createElement('p'); p.textContent = text; body.append(p); return;
    }
    const pieces = text.split(/```/g);
    pieces.forEach((piece,index) => {
      if (index % 2) {
        const newline = piece.indexOf('\n');
        const language = newline < 0 ? '' : piece.slice(0,newline).trim();
        const codeText = newline < 0 ? piece : piece.slice(newline+1).replace(/\n$/, '');
        const block = document.createElement('div'); block.className = 'lm-code';
        const bar = document.createElement('div'); bar.className = 'lm-code-bar';
        const label = document.createElement('span'); label.textContent = language || 'code';
        bar.append(label,copyButton(codeText));
        const pre = document.createElement('pre'), code = document.createElement('code'); code.textContent = codeText;
        pre.append(code); block.append(bar,pre); body.append(block);
      } else {
        for (const paragraph of piece.split(/\n\n+/)) {
          if (!paragraph.trim()) continue;
          const heading = paragraph.match(/^#{1,4}\s+([^\n]+)$/);
          if (heading) {
            const node = document.createElement('h3'); inline(node,heading[1]); body.append(node);
            continue;
          }
          if (paragraph.startsWith('> ')) {
            const quote = document.createElement('blockquote'); quote.className = 'lm-quote';
            const clean = paragraph.split('\n').map(l => l.replace(/^>\s?/, '')).join('\n');
            inline(quote, clean); body.append(quote);
            continue;
          }
          const lines = paragraph.split('\n');
          const isUList = lines.every(l => /^[-*]\s+/.test(l));
          const isOList = lines.every(l => /^\d+\.\s+/.test(l));
          if (isUList && lines.length > 0) {
            const ul = document.createElement('ul'); ul.className = 'lm-list';
            for (const line of lines) {
              const li = document.createElement('li'); inline(li, line.replace(/^[-*]\s+/, '')); ul.append(li);
            }
            body.append(ul);
            continue;
          }
          if (isOList && lines.length > 0) {
            const ol = document.createElement('ol'); ol.className = 'lm-list';
            for (const line of lines) {
              const li = document.createElement('li'); inline(li, line.replace(/^\d+\.\s+/, '')); ol.append(li);
            }
            body.append(ol);
            continue;
          }
          const node = document.createElement('p'); inline(node,paragraph); body.append(node);
        }
      }
    });
  }
  function addMessage(message) {
    const article = document.createElement('article'); article.className = 'lm-message'; article.dataset.role = message.role;
    const label = document.createElement('div'); label.className = 'lm-message-label';
    const name = document.createElement('span'); name.textContent = message.role === 'user' ? 'You' : 'Assistant';
    const button = copyButton(() => message.content); button.classList.add('lm-message-copy');
    label.append(name,button);
    const body = document.createElement('div'); body.className = 'lm-message-body';
    article.append(label,body); $('lm-messages').append(article);
    message.element = article; message.body = body;
    if (message.content) renderText(body,message.content,message.role);
    else { const thinking = document.createElement('span'); thinking.className='lm-thinking'; thinking.textContent='Reading your message'; body.append(thinking); }
  }
  messages.forEach(addMessage);
  function bottom(force = false) {
    if (stick || force) { main.scrollTop = main.scrollHeight; $('lm-jump').hidden = true; }
  }
  function schedulePaint() {
    if (paintFrame) return;
    paintFrame = requestAnimationFrame(() => {
      paintFrame = 0;
      if (active) {
        // Keep streaming cheap; format Markdown when the reply finishes.
        let pre = active.assistant.body.querySelector('.lm-long-text');
        if (!pre) { pre = document.createElement('pre'); pre.className = 'lm-long-text'; active.assistant.body.replaceChildren(pre); }
        pre.textContent = active.assistant.content;
        let cursor = active.assistant.body.querySelector('.lm-cursor');
        if (!cursor) {
          cursor = document.createElement('span'); cursor.className = 'lm-cursor'; cursor.textContent = '▍';
          active.assistant.body.append(cursor);
        }
        bottom();
      }
    });
  }
  function composer() {
    const draft = editor.value;
    if (editor.clientWidth && (draft !== measuredDraft || editor.clientWidth !== measuredWidth || innerHeight !== measuredHeight)) {
      const scroll = editor.scrollTop;
      measuredDraft = draft;
      measuredWidth = editor.clientWidth;
      measuredHeight = innerHeight;
      editor.style.height = 'auto';
      editor.style.height = Math.min(editor.scrollHeight, innerHeight <= 240 ? 26 : Math.min(160, innerHeight * .28)) + 'px';
      editor.scrollTop = scroll;
    }
    const chars = draft.length;
    hasDraft = !!draft.trim();
    $('lm-count').textContent = chars ? `${chars.toLocaleString()} characters` : '';
    const clearBtn = $('lm-clear');
    if (clearBtn) clearBtn.hidden = !chars;
    $('lm-send').disabled = !state.running || state.busy || !!active || !hasDraft;
  }
  function focusEditor() { editor.focus({preventScroll:true}); composer(); }
  function insertText(text, target = editor, start = target.selectionStart, end = target.selectionEnd) {
    if (target === editor) {
      const value = editor.value.slice(0,start) + text + editor.value.slice(end);
      if (bytes(value) > MAX_TEXT) { feedback('That paste exceeds the 1 MB input limit. Split it into smaller messages; your current text has been kept.'); return; }
      editor.setRangeText(text,start,end,'end'); composer(); saveDraft(); focusEditor();
    } else if (target === $('lm-prompt-name') || target === $('lm-prompt-body')) {
      if (target.value.length - (end - start) + text.length > target.maxLength) {
        promptFeedback('That paste is too long for this field.');
        return;
      }
      target.setRangeText(text,start,end,'end');
    } else if (target === $('lm-context') && /^\d+$/.test(text.trim())) target.value = text.trim();
  }
  function paste() {
    const target = document.activeElement?.matches('#lm :is(input,textarea)') ? document.activeElement : editor;
    const id = clipboardId = clipboardId % 99999 + 1;
    clipboardRequests.set(id,{target,start:target.selectionStart,end:target.selectionEnd});
    post('lm-paste',{requestId:id});
    setTimeout(() => { clipboardRequests.delete(id); },5000);
  }
  function clipboard(action) {
    const target = document.activeElement;
    const textField = target?.matches('#lm textarea, #lm input[type="text"]');
    if (action === 'paste') { paste(); return; }
    if (action === 'selectAll') {
      if (textField) target.select();
      return;
    }
    if (action === 'copy' || action === 'cut') {
      if (textField && target.selectionStart !== target.selectionEnd) {
        const start = target.selectionStart, end = target.selectionEnd, original = target.value;
        copy(original.slice(start,end),null, action === 'cut' ? () => {
          if (target.value !== original) return;
          target.setRangeText('',start,end,'end');
          if (target === editor) { composer(); saveDraft(); }
        } : null);
      } else {
        const selection = window.getSelection();
        if (selection?.anchorNode && root.contains(selection.anchorNode) && selection.toString()) copy(selection.toString());
      }
    }
  }
  function apply() {
    const {phase,busy,running,model} = state;
    const loading = busy && ['starting','testing','verifying','downloading','scanning','benchmarking'].includes(phase);
    const select = $('lm-model-select');
    if ([...select.options].some(option => option.value === state.selected)) select.value = state.selected;
    select.disabled = busy || !select.value;
    select.title = state.selected || '';
    root.dataset.model = String(model);
    $('lm-run').hidden = !model || running || loading;
    $('lm-run').disabled = !model || busy;
    $('lm-kill').hidden = !running;
    for (const id of ['lm-browse','lm-settings-browse','lm-scan','lm-rescan','lm-download-qwen']) $(id).disabled = busy;
    $('lm-download-qwen').hidden = !!state.qwenDownloaded;
    $('lm-setup').hidden = running && !loading;
    $('lm-empty').hidden = !running || loading || messages.length > 0;
    $('lm-messages').hidden = messages.length === 0;
    $('lm-setup-title').textContent = loading ? ({downloading:'Downloading Qwen', scanning:'Finding models'}[phase] || 'Preparing model') : model ? 'Start your model' : 'Open a local model';
    $('lm-setup-actions').hidden = loading || model;
    $('lm-download').hidden = model || busy;
    $('lm-download').textContent = state.downloaded > 0 ? 'Resume Qwen download' : 'Download Qwen · 986 MB';
    $('lm-progress-area').hidden = phase !== 'downloading';
    $('lm-progress').value = state.downloaded || 0;
    $('lm-progress-size').textContent = `${mb(state.downloaded || 0)} / ${mb(state.total)}`;
    $('lm-progress-percent').textContent = Math.min(100,100 * (state.downloaded || 0) / state.total).toFixed(1) + '%';
    const remaining = state.speed > 0 ? Math.ceil((state.total - state.downloaded) / state.speed) : null;
    const eta = remaining === null ? 'Estimating time remaining…' : remaining < 60 ? `About ${remaining}s remaining` : `About ${Math.ceil(remaining/60)} min remaining`;
    $('lm-progress-time').textContent = state.speed > 0 ? `${mb(state.speed)}/s · ${eta}` : eta;
    $('lm-cancel-setup').hidden = !busy || !loading;
    $('lm-cancel-setup').textContent = phase === 'downloading' ? 'Pause download' : 'Cancel';
    $('lm-setup-status').textContent = (loading ? state.detail : '') ||
      (model ? 'Press Start to load the selected model.' : 'Choose a GGUF file from this PC or a USB drive.');
    $('lm-benchmark').disabled = busy || !model;
    $('lm-use-cpu').hidden = !model || state.backend !== 'Vulkan' || !(running || state.comparison);
    $('lm-use-cpu').disabled = busy;
    $('lm-backend').textContent = state.comparison || (phase === 'benchmarking' ? state.detail :
      running && state.backend ? `Running on ${state.backend}.` : 'CPU by default. Compare with your selected model.');
    $('lm-context-apply').disabled = busy;
    $('lm-context').disabled = busy;
    if ($('lm-settings').hidden || busy) $('lm-context').value = state.context;
    $('lm-new').hidden = !running && !messages.length;
    $('lm-new').disabled = !!active || busy;
    $('lm-send').hidden = !!active || (busy && !loading);
    $('lm-stop').hidden = !active && (!busy || loading);
    $('lm-chat-form').hidden = !running && !messages.length;
    const status = $('lm-status');
    status.dataset.state = busy ? 'busy' : running ? 'ready' : 'idle';
    const statusText = busy ? ({prefill:'Reading',generating:'Writing',testing:'Testing',benchmarking:'Comparing',starting:'Loading',verifying:'Verifying',downloading:'Downloading',scanning:'Scanning'}[phase] || 'Working') : running ? 'Offline' : model ? 'Stopped' : 'Setup';
    if (status.lastElementChild.textContent !== statusText) status.lastElementChild.textContent = statusText;
    if (state.error && state.error !== shownError) feedback(state.error);
    shownError = state.error;
    composer();
  }
  function finish(message) {
    if (!active || message.requestId !== active.id) return;
    cancelAnimationFrame(paintFrame); paintFrame = 0;
    if (!message.ok && !active.assistant.content) {
      active.assistant.element.remove(); active.user.element.remove();
      messages.splice(-2,2);
      // A rejected oversized prompt stays editable, with every character preserved.
      if (!editor.value) editor.value = active.draft;
    } else {
      renderText(active.assistant.body,active.assistant.content,'assistant');
    }
    if (message.error) feedback(message.error);
    else if (message.cancelled) feedback('Reply stopped. You can continue chatting.');
    active = null; save(); saveDraft(); apply(); bottom();
  }
  host?.addEventListener('message', event => {
    const m = event.data;
    if (!m || typeof m !== 'object') return;
    if (m.type === 'lm-state') { state = m; apply(); }
    else if(m.type==='lm-models' && Array.isArray(m.models)) {
      $('lm-model-select').replaceChildren();
      for(const model of m.models) {
        const option=document.createElement('option');option.value=model.path;option.textContent=`${model.name} · ${model.source}`;
        $('lm-model-select').append(option);
      }
      if(!m.models.length){const option=document.createElement('option');option.textContent='No installed models found';option.value='';$('lm-model-select').append(option);}
      apply();
    }
    else if (m.type === 'lm-delta' && active?.id === m.requestId) { active.assistant.content += m.text; schedulePaint(); }
    else if (m.type === 'lm-tokens' && active?.id === m.requestId) {
      active.user.element.querySelector('.lm-message-label>span').textContent = `YOU · ${m.tokens.toLocaleString()} prompt tokens`;
    } else if (m.type === 'lm-done') finish(m);
    else if (m.type === 'lm-clipboard-action' && visible) clipboard(m.action);
    else if (m.type === 'lm-paste-result') {
      const pending = clipboardRequests.get(m.requestId); clipboardRequests.delete(m.requestId);
      if (!pending || !visible) return;
      if (m.ok && typeof m.text === 'string') insertText(m.text,pending.target,pending.start,pending.end);
      else feedback('Could not paste text. Copy plain text or code and try again (up to 1 MB).');
    } else if (m.type === 'lm-browse-result') {
      if (m.path && visible) { feedback(''); post('lm-add', {path: m.path}); }
    } else if (m.type === 'lm-copy-result') {
      const pending = clipboardRequests.get(m.requestId); clipboardRequests.delete(m.requestId);
      if (!pending) return;
      if (m.ok) {
        pending.after?.();
        if (pending.button?.isConnected) {
          pending.button.textContent='✓ Copied';
          pending.button.classList.add('lm-copied');
          setTimeout(() => { pending.button.textContent='Copy'; pending.button.classList.remove('lm-copied'); }, 1500);
        }
      } else feedback('Could not copy to the clipboard. Try again.');
    }
  });
  window.addEventListener('cronq-app-state', event => {
    const entered = event.detail.app === 'lm';
    if (entered && !visible) { post('lm-ready'); requestAnimationFrame(() => { composer(); bottom(true); }); }
    visible = entered;
  });
  $('lm-download').addEventListener('click', () => { feedback(''); post('lm-download'); });
  $('lm-run').addEventListener('click', () => { feedback(''); post('lm-start'); });
  $('lm-kill').addEventListener('click', () => post('lm-unload'));
  $('lm-model-select').addEventListener('change', () => { feedback(''); post('lm-select',{path:$('lm-model-select').value}); });
  $('lm-rescan')?.addEventListener('click', () => { feedback(''); post('lm-scan'); });
  $('lm-scan').addEventListener('click', () => { feedback(''); post('lm-scan'); });
  $('lm-download-qwen').addEventListener('click', () => { feedback(''); post('lm-download'); });
  for (const id of ['lm-browse','lm-settings-browse']) $(id).addEventListener('click', () => post('lm-browse'));
  for (const id of ['lm-stop','lm-cancel-setup']) $(id).addEventListener('click', () => post('lm-cancel'));
  function showSettings(open) {
    if (open) showPrompts(false);
    $('lm-settings').hidden = !open;
    if (open) $('lm-context').value = state.context;
    $('lm-settings-toggle').setAttribute('aria-expanded',String(open));
  }
  $('lm-settings-toggle').addEventListener('click', () => showSettings($('lm-settings').hidden));
  function showPrompts(open) {
    if (open) showSettings(false);
    $('lm-prompts').hidden = !open;
    $('lm-prompts-toggle').setAttribute('aria-expanded',String(open));
  }
  renderPrompts();
  $('lm-prompts-toggle').addEventListener('click', () => showPrompts($('lm-prompts').hidden));
  $('lm-prompt-add').addEventListener('click', () => {
    promptFeedback('');
    $('lm-prompt-form').hidden = false;
    $('lm-prompt-name').focus();
  });
  function closePromptForm() {
    $('lm-prompt-form').reset();
    $('lm-prompt-form').hidden = true;
  }
  $('lm-prompt-cancel').addEventListener('click', () => {
    closePromptForm();
    promptFeedback('');
  });
  $('lm-prompt-form').addEventListener('submit', event => {
    event.preventDefault();
    const name = $('lm-prompt-name').value.trim();
    const body = $('lm-prompt-body').value;
    if (!name || !body.trim()) { promptFeedback('Enter a name and prompt.'); return; }
    const next = [...savedPrompts,{name,body}];
    try { localStorage.setItem(PROMPTS,JSON.stringify(next)); }
    catch { promptFeedback('Could not save the prompt on this PC.'); return; }
    savedPrompts = next;
    renderPrompts();
    closePromptForm();
    promptFeedback('Prompt saved.');
  });
  root.addEventListener('pointerdown', event => {
    if (!event.target.closest('#lm-settings, #lm-settings-toggle')) showSettings(false);
    if (!event.target.closest('#lm-prompts, #lm-prompts-toggle')) showPrompts(false);
  });
  $('lm-use-cpu').addEventListener('click', () => {
    feedback('');
    post('lm-cpu');
  });
  $('lm-benchmark').addEventListener('click', () => {
    feedback('');
    post('lm-benchmark');
  });
  $('lm-context-form').addEventListener('submit', event => {
    event.preventDefault();
    if (!$('lm-context-form').reportValidity()) return;
    feedback(''); post('lm-context',{context:Number($('lm-context').value)});
  });
  $('lm-chat-form').addEventListener('submit', event => {
    event.preventDefault();
    if (!editor.value.trim() || active || state.busy || !state.running) return;
    const draft = editor.value;
    if (bytes(draft) > MAX_TEXT) { feedback('This message exceeds 1 MB. Split it into smaller messages.'); return; }
    const user = {role:'user',content:draft}, assistant = {role:'assistant',content:''};
    const history = JSON.stringify([...messages.map(({role,content}) => ({role,content})),user]);
    if (bytes(history) > MAX_HISTORY || messages.length >= 254) { feedback('This conversation is too large. Start a new chat; your draft will be kept.'); return; }
    feedback('');
    const id = nextRequest = nextRequest % 999999999 + 1;
    messages.push(user,assistant); addMessage(user); addMessage(assistant);
    active = {id,user,assistant,draft};
    editor.value=''; stick=true; saveDraft(); apply(); bottom(true);
    post('lm-send',{requestId:id,history});
  });
  $('lm-new').addEventListener('click', () => {
    if (active || state.busy) return;
    messages=[]; $('lm-messages').replaceChildren(); feedback(''); save(); apply(); focusEditor();
  });
  $('lm-paste').addEventListener('mousedown', event => event.preventDefault());
  $('lm-paste').addEventListener('click', paste);
  $('lm-clear')?.addEventListener('click', () => { editor.value = ''; composer(); saveDraft(); focusEditor(); });
  editor.addEventListener('input', () => { composer(); saveDraft(); });
  editor.addEventListener('paste', event => {
    const text=event.clipboardData?.getData('text/plain');
    if (typeof text === 'string') { event.preventDefault(); insertText(text); }
  });
  editor.addEventListener('dragover', event => {
    event.preventDefault();
    event.dataTransfer.dropEffect = 'copy';
    editor.classList.add('lm-drag-over');
  });
  editor.addEventListener('dragleave', () => { editor.classList.remove('lm-drag-over'); });
  editor.addEventListener('drop', event => {
    event.preventDefault();
    editor.classList.remove('lm-drag-over');
    const files = event.dataTransfer?.files;
    if (files && files.length > 0) {
      const file = files[0];
      if (file.size > MAX_TEXT) { feedback('That file exceeds the 1 MB limit. Choose a smaller file.'); return; }
      const reader = new FileReader();
      reader.onload = e => { if (typeof e.target?.result === 'string') insertText(e.target.result); };
      reader.readAsText(file);
    }
  });
  root.addEventListener('keydown', event => {
    if ((event.ctrlKey || event.metaKey) && !event.altKey && ['v','c','x','a'].includes(event.key.toLowerCase())) {
      if (document.activeElement === $('lm-context')) return;
      event.preventDefault(); clipboard(({v:'paste',c:'copy',x:'cut',a:'selectAll'})[event.key.toLowerCase()]);
    }
  });
  editor.addEventListener('keydown', event => {
    if (event.key === 'Enter' && !event.shiftKey && !event.isComposing && !event.ctrlKey && !event.altKey) {
      event.preventDefault(); $('lm-chat-form').requestSubmit();
    } else if (event.key === 'Tab') {
      event.preventDefault();
      if (event.shiftKey) {
        const start = editor.selectionStart, end = editor.selectionEnd;
        const text = editor.value;
        const lineStart = text.lastIndexOf('\n', start - 1) + 1;
        if (start === end) {
          if (text.slice(lineStart, lineStart + 4) === '    ') editor.setRangeText('', lineStart, lineStart + 4, 'end');
          else if (text[lineStart] === '\t') editor.setRangeText('', lineStart, lineStart + 1, 'end');
        } else {
          const selected = text.slice(lineStart, end);
          const unindented = selected.replace(/^( {1,4}|\t)/gm, '');
          editor.setRangeText(unindented, lineStart, end, 'select');
        }
        composer(); saveDraft();
      } else if (!event.ctrlKey && !event.altKey) {
        insertText('    ');
      }
    }
  });
  root.addEventListener('focusin', event => {
    if (visible && event.target.matches('textarea,input')) post('lm-focus',{active:true});
  });
  root.addEventListener('focusout', () => setTimeout(() => {
    if (visible && !root.querySelector('textarea:focus,input:focus')) post('lm-focus',{active:false});
  },0));
  main.addEventListener('scroll', () => {
    stick = main.scrollHeight-main.scrollTop-main.clientHeight < 65;
    $('lm-jump').hidden = stick || !messages.length;
  },{passive:true});
  $('lm-jump').addEventListener('click', () => { stick=true; bottom(true); });
  window.addEventListener('resize', composer);
  apply();
})();
