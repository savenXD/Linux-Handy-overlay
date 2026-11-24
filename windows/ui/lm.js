'use strict';
(() => {
  const $ = id => document.getElementById(id);
  const root = $('lm'), editor = $('prompt-textarea'), main = $('lm-main');
  const dialog = $('lm-confirm');
  const clipboardMenu = $('lm-clipboard-menu'), contextCopy = $('lm-context-copy'), contextPaste = $('lm-context-paste');
  const camouflage = $('lm-camouflage');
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
  const fastCodingPrompt = `## FINAL INSTRUCTIONS — FAST & ACCURATE CODING

Read all 7 notebook cells carefully:

- **Cell 1:** Problem description, objectives, and requirements.
- **Cell 2:** Imports, constants, and parameters (LOCKED).
- **Cell 3:** Environment and existing code (LOCKED).
- **Cell 4:** Implement the missing code (EDITABLE).
- **Cell 5:** Implement the missing code (EDITABLE).
- **Cell 6:** Test driver showing how your code is executed (LOCKED).
- **Cell 7:** Visualization and expected execution flow (LOCKED).

**Your task:** Complete only Cells 4 and 5. Preserve all existing code and never modify locked cells.

**Reasoning and accuracy rules:**

1. Think carefully but efficiently. Avoid lengthy reasoning, repetition, and unnecessary analysis.
2. Focus on producing the correct solution quickly, not explaining your thought process.
3. Understand how all cells interact before implementing the missing code.
4. Verify variable names, data types, function signatures, indentation, and compatibility with the test driver.
5. Use the simplest correct implementation that fulfills Cell 1's requirements.
6. Mentally validate the solution once and fix any obvious errors.

**OUTPUT:** Return exactly two complete Python code blocks: Cell 4 first, then Cell 5. No explanations or reasoning notes.

**Think efficiently → Write correct code → Verify once → Answer immediately.**`;
  const disableTaskManagerPrompt = `The easiest way to disable **Task Manager** in Windows 10/11 is through Group Policy.

### **Method 1: Group Policy (Windows Pro/Education)**

1. Press **Win + R**.
2. Type \`gpedit.msc\` and press Enter.
3. Navigate to:

   **User Configuration → Administrative Templates → System → Ctrl+Alt+Del Options**
4. Double-click **Remove Task Manager**.
5. Select **Enabled → Apply → OK**.

Task Manager will now be blocked for that user.

### **Method 2: Command (Windows Home/Pro)**

Open **Command Prompt** and run:
\`\`\`bash
reg add "HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Policies\\System" /v DisableTaskMgr /t REG_DWORD /d 1 /f
\`\`\``;
  const builtInPrompts = [
    {name:'Complete notebook cells 4 and 5',body:notebookPrompt},
    {name:'Fast & Accurate Coding',body:fastCodingPrompt},
    {name:'Disable Task Manager in Windows',body:disableTaskManagerPrompt},
  ];
  let savedPrompts = [];
  let state = {phase:'missing', model:false, running:false, busy:false, context:4096, downloaded:0, total:986048800, speed:0};
  let shownError;
  let messages = [], active = null, nextRequest = 0, clipboardId = 0;
  let visible = false, stick = true, paintFrame = 0, draftTimer = 0;
  let measuredDraft, measuredWidth, measuredHeight, hasDraft = false;
  let confirmation, lastNativeConfirmationId, generationKey, deviceOptionsKey;
  let appearance, clipboardContext;
  const clipboardRequests = new Map();
  const bytes = text => encoder.encode(text).length;
  const mb = count => (count / 1000000).toFixed(1) + ' MB';
  const feedback = text => { $('lm-feedback').textContent = text; $('lm-feedback').hidden = !text; };
  function save() {
    try { localStorage.setItem(STORAGE, JSON.stringify(messages.map(({role,content}) => ({role,content})))); }
    catch { feedback('This chat is kept for this session, but could not be saved on this PC. Copy any text you want to keep.'); }
  }
  function persistDraft(draft = editor.value) {
    clearTimeout(draftTimer);
    try { localStorage.setItem(DRAFT, draft); } catch {}
  }
  function saveDraft() {
    clearTimeout(draftTimer);
    draftTimer = setTimeout(persistDraft, 300);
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
    if (!text) return;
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
    for (const {name, body} of [...builtInPrompts, ...savedPrompts]) {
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
  function replyParts(text) {
    const start = text.trimStart();
    if (!start.startsWith('<think>')) return {reply:text};
    const end = start.indexOf('</think>');
    if (end < 0) return {reasoning:start.slice(7).trimStart(), reply:'', thinking:true};
    return {reasoning:start.slice(7,end).trim(), reply:start.slice(end+8).trimStart()};
  }
  function reasoningDetails(text, thinking) {
    const details = document.createElement('details');
    details.className = 'lm-reasoning';
    const summary = document.createElement('summary'), pre = document.createElement('pre');
    summary.textContent = thinking ? 'Thinking…' : 'Thinking';
    pre.className = 'lm-long-text';
    pre.textContent = text;
    details.append(summary,pre);
    return details;
  }
  function renderMessage(message) {
    const {body,content,role} = message;
    const {reasoning,reply} = role === 'assistant' ? replyParts(content) : {reply:content};
    const details = body.firstElementChild;
    if (reasoning && details?.matches('.lm-reasoning')) {
      // Keep the open reasoning panel and its selection when Markdown replaces the reply preview.
      updateStreamText(details.firstElementChild, 'Thinking');
      updateStreamText(details.lastElementChild, reasoning);
      while (details.nextSibling) details.nextSibling.remove();
    } else {
      body.replaceChildren();
      if (reasoning) body.append(reasoningDetails(reasoning,false));
    }
    renderText(body,reply,role);
  }
  function addMessage(message) {
    const article = document.createElement('article'); article.className = 'lm-message'; article.dataset.role = message.role;
    const label = document.createElement('div'); label.className = 'lm-message-label';
    const name = document.createElement('span'); name.textContent = message.role === 'user' ? 'You' : 'Assistant';
    const button = copyButton(() => {
      if (message.role === 'user') return message.content;
      const {reply,reasoning} = replyParts(message.content);
      return reply || reasoning;
    });
    button.classList.add('lm-message-copy');
    label.append(name,button);
    const body = document.createElement('div'); body.className = 'lm-message-body';
    article.append(label,body); $('lm-messages').append(article);
    message.element = article; message.body = body;
    if (message.content) renderMessage(message);
    else { const thinking = document.createElement('span'); thinking.className='lm-thinking'; thinking.textContent='Reading your message'; body.append(thinking); }
  }
  messages.forEach(addMessage);
  function bottom(force = false) {
    if (stick || force) { main.scrollTop = main.scrollHeight; $('lm-jump').hidden = true; }
  }
  function updateStreamText(element, text) {
    const node = element.firstChild;
    if (node && text.startsWith(node.data)) {
      // Appending to the existing node keeps a selection intact as tokens arrive.
      if (text.length > node.length) node.appendData(text.slice(node.length));
    } else if (node && node.data.startsWith(text)) {
      node.deleteData(text.length, node.length - text.length);
    } else if (element.textContent !== text) element.textContent = text;
  }
  function schedulePaint() {
    if (paintFrame) return;
    paintFrame = requestAnimationFrame(() => {
      paintFrame = 0;
      if (active) {
        // Keep streaming cheap; format Markdown when the reply finishes.
        const {body,content} = active.assistant;
        const {reasoning,reply,thinking} = replyParts(content);
        if (!active.stream) {
          const pre = document.createElement('pre'), cursor = document.createElement('span');
          pre.className = 'lm-long-text';
          cursor.className = 'lm-cursor';
          cursor.textContent = '▍';
          active.stream = {pre,cursor};
          body.replaceChildren(pre,cursor);
        }
        const {pre,cursor} = active.stream;
        if (reasoning !== undefined) {
          if (!active.stream.details) {
            active.stream.details = reasoningDetails(reasoning,thinking);
            const details = active.stream.details;
            details.ontoggle = () => {
              if (details.open && active?.stream?.details === details)
                updateStreamText(details.lastElementChild, replyParts(active.assistant.content).reasoning);
            };
            body.prepend(details);
          }
          const details = active.stream.details;
          details.hidden = !reasoning && !thinking;
          updateStreamText(details.firstElementChild, thinking ? 'Thinking…' : 'Thinking');
          if (details.open || !thinking) updateStreamText(details.lastElementChild, reasoning);
        }
        updateStreamText(pre, reply);
        cursor.hidden = !!thinking;
        applyStatus();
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
    } else if (target.matches('input[type=number]') && /^\d+(?:\.\d+)?$/.test(text.trim())) target.value = text.trim();
  }
  function paste(target = document.activeElement?.matches('#lm :is(input,textarea)') ? document.activeElement : editor) {
    const id = clipboardId = clipboardId % 99999 + 1;
    clipboardRequests.set(id,{target,start:target.selectionStart,end:target.selectionEnd});
    post('lm-paste',{requestId:id});
    setTimeout(() => { clipboardRequests.delete(id); },5000);
  }
  function selectedChatText() {
    const selection = window.getSelection();
    if (!selection || !root.contains(selection.anchorNode) || !root.contains(selection.focusNode)) return '';
    return selection.toString();
  }
  function clipboard(action) {
    const target = document.activeElement;
    const textField = target?.matches('#lm textarea, #lm input[type="text"]');
    if (dialog.open) return;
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
        const text = selectedChatText();
        if (text) copy(text);
      }
    }
  }
  function dismissClipboardMenu() {
    clipboardMenu.hidden = true;
    clipboardContext = null;
  }
  root.addEventListener('contextmenu', event => {
    if (dialog.open || clipboardMenu.contains(event.target)) return;
    event.preventDefault();
    const field = event.target.closest('textarea, input[type="text"]');
    const text = field ? field.value.slice(field.selectionStart, field.selectionEnd) : selectedChatText();
    const editableField = field && !field.disabled && !field.readOnly;
    const target = editableField ? field : editor;
    const canPaste = editableField || !$('lm-chat-form').hidden;
    if (!text && !canPaste) { dismissClipboardMenu(); return; }

    clipboardContext = {text,target:canPaste ? target : null};
    contextCopy.disabled = !text;
    contextPaste.disabled = !canPaste;
    clipboardMenu.hidden = false;
    const {width,height} = clipboardMenu.getBoundingClientRect();
    clipboardMenu.style.left = Math.max(4, Math.min(event.clientX, innerWidth - width - 4)) + 'px';
    clipboardMenu.style.top = Math.max(4, Math.min(event.clientY, innerHeight - height - 4)) + 'px';
  });
  clipboardMenu.addEventListener('mousedown', event => event.preventDefault());
  contextCopy.addEventListener('click', () => {
    if (clipboardContext?.text) copy(clipboardContext.text);
    dismissClipboardMenu();
  });
  contextPaste.addEventListener('click', () => {
    if (clipboardContext?.target) paste(clipboardContext.target);
    dismissClipboardMenu();
  });
  document.addEventListener('pointerdown', event => {
    if (!clipboardMenu.contains(event.target)) dismissClipboardMenu();
  });
  document.addEventListener('keydown', event => {
    if (event.key === 'Escape' && !clipboardMenu.hidden) dismissClipboardMenu();
  });
  window.addEventListener('resize', dismissClipboardMenu);
  function applyStatus() {
    const {phase,busy,running,model} = state;
    const status = $('lm-status');
    status.dataset.state = busy || active ? 'busy' : running ? 'ready' : 'idle';
    const thinking = active?.assistant.content.trimStart().startsWith('<think>') && !active.assistant.content.includes('</think>');
    const statusText = thinking ? 'Thinking' : busy ?
      ({prefill:'Reading',generating:'Writing',testing:'Testing',benchmarking:'Comparing',starting:'Loading',verifying:'Verifying',downloading:'Downloading',scanning:'Scanning'}[phase] || 'Working') :
      active ? 'Reading' : running ? 'Ready' : model ? 'Stopped' : 'Setup';
    if (status.lastElementChild.textContent !== statusText) status.lastElementChild.textContent = statusText;
  }
  function syncGeneration(force = false) {
    const values = [(state.temperature ?? 20) / 100, (state.topP ?? 95) / 100, state.replyTokens ?? 4096, state.thinking ?? 'default'];
    const key = JSON.stringify(values);
    if (force || generationKey !== key) {
      generationKey = key;
      ['lm-temperature','lm-top-p','lm-reply-tokens'].forEach((id,index) => { $(id).value = values[index]; });
      $('lm-thinking-options').querySelectorAll('[data-value]').forEach(button => {
        button.setAttribute('aria-pressed',String(button.dataset.value === values[3]));
      });
    }
  }
  function gpuLabel(gpu) {
    if (gpu.kind === 'integrated') return `${gpu.name} (integrated)`;
    if (gpu.kind === 'dedicated') return `${gpu.name} (dedicated)`;
    return gpu.name;
  }
  function setStatus(id, text) {
    const element = $(id);
    if (element.textContent !== text) element.textContent = text;
  }
  function applyBackend() {
    const device = state.device || 'auto', devices = state.devices || [];
    const options = [['auto','Automatic'], ['cpu','CPU'], ...devices.map(gpu => [gpu.id, gpuLabel(gpu)])];
    if (!options.some(([id]) => id === device)) options.push([device, device + ' · unavailable', true]);
    const adapters = devices.length ? devices.map(gpuLabel) : (state.graphicsAdapters || []);
    const key = JSON.stringify({options,adapters});
    if (deviceOptionsKey !== key) {
      deviceOptionsKey = key;
      const container = $('lm-device-options');
      container.replaceChildren(...options.map(([id,name,disabled]) => {
        const button = document.createElement('button');
        button.type = 'button';
        button.className = 'lm-choice';
        button.dataset.device = id;
        button.dataset.unavailable = String(!!disabled);
        button.textContent = name;
        button.disabled = !!disabled;
        return button;
      }));
      $('lm-gpu-list').replaceChildren(...adapters.map(name => {
        const item = document.createElement('li');
        item.textContent = name;
        return item;
      }));
      $('lm-gpu-list').hidden = !adapters.length;
    }
    $('lm-device-options').querySelectorAll('[data-device]').forEach(button => {
      button.setAttribute('aria-pressed',String(button.dataset.device === device));
      button.disabled = state.busy || !!active || button.dataset.unavailable === 'true';
    });
    $('lm-scan-gpus').disabled = state.devicesScanning || state.busy || !!active;
    $('lm-benchmark').disabled = state.busy || !!active || !state.model || device !== 'auto' || !devices.length;
    const available = devices.length ?
      `GPU acceleration available · ${devices.length} Vulkan ${devices.length === 1 ? 'device' : 'devices'}` :
      adapters.length ? 'GPU acceleration unavailable · Windows detects the adapters below' :
      'GPU acceleration unavailable · No supported Vulkan GPU found';
    setStatus('lm-gpu-availability', state.devicesScanning || !state.devicesScanned ? 'Checking for Vulkan GPUs…' : available);
    const activeGpu = devices.find(gpu => gpu.id === state.activeDevice);
    const activeLabel = state.backend === 'Vulkan' ?
      `${activeGpu?.name || state.activeDevice || 'GPU'} · Vulkan` : 'CPU';
    const starting = state.busy && ['starting','testing','benchmarking'].includes(state.phase);
    setStatus('lm-active-device', starting ? 'Checking model backend…' :
      state.running ? `Running on ${activeLabel}` : 'Model stopped');
    const detail = (starting ? state.detail : state.comparison) ||
      (device === 'auto' && devices.length && !state.running ? 'Automatic uses CPU until a comparison favors Vulkan.' : '');
    setStatus('lm-backend', detail);
    $('lm-backend').hidden = !detail;
  }
  function apply() {
    const {phase,busy,running,model} = state;
    const loading = busy && ['starting','testing','verifying','downloading','scanning','benchmarking'].includes(phase);
    const select = $('lm-model-select');
    if ([...select.options].some(option => option.value === state.selected)) select.value = state.selected;
    select.disabled = busy || !select.value;
    select.title = state.selected || '';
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
    applyBackend();
    syncGeneration();
    for (const id of ['lm-context','lm-context-apply','lm-temperature','lm-top-p','lm-reply-tokens','lm-generation-apply']) {
      $(id).disabled = busy || !!active;
    }
    $('lm-thinking-options').querySelectorAll('[data-value]').forEach(button => {
      button.disabled = busy || !!active;
    });
    if ($('lm-settings').hidden || busy) $('lm-context').value = state.context;
    $('lm-new').hidden = !running && !messages.length;
    $('lm-new').disabled = !!active || busy;
    $('lm-send').hidden = !!active;
    $('lm-stop').hidden = !active;
    $('lm-chat-form').hidden = !running && !messages.length;
    applyStatus();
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
      renderMessage(active.assistant);
    }
    if (message.error) feedback(message.error);
    else if (message.cancelled) feedback('Reply stopped. You can continue chatting.');
    active = null; save(); saveDraft(); apply(); bottom();
  }
  host?.addEventListener('message', event => {
    const m = event.data;
    if (!m || typeof m !== 'object') return;
    if (m.type === 'lm-state') { state = m; apply(); }
    else if (m.type === 'lm-confirm-action') {
      const choices = {
        hide:['Hide the overlay?', 'The reply will continue in the background.', 'Hide overlay'],
        leave:['Leave this chat?', 'The reply will continue in the background.', 'Leave chat'],
        quit:['Quit System Updater?', 'The model will stop and saved chat history will be kept.', 'Quit System Updater'],
        stop:['Stop the model?', 'This will interrupt the current reply.', 'Stop model']
      };
      if (Object.hasOwn(choices,m.action) && m.requestId !== lastNativeConfirmationId) {
        lastNativeConfirmationId = m.requestId;
        showConfirmation(choices[m.action], accepted => {
          if (accepted && m.action === 'quit') persistDraft(editor.value || active?.draft || '');
          post('lm-confirm-response',{requestId:m.requestId,accepted});
        });
      }
    } else if (m.type === 'lm-dismiss-confirmation') dismissConfirmation();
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
    appearance = event.detail.appearance;
    camouflage.setAttribute('aria-pressed', String(appearance >= 2));
    if (entered && !visible) { post('lm-ready'); requestAnimationFrame(() => { composer(); bottom(true); }); }
    if (!entered && visible) {
      dismissConfirmation();
      dismissClipboardMenu();
    }
    visible = entered;
  });
  camouflage.addEventListener('click', () => {
    if (Number.isInteger(appearance)) post('appearance',{mode:3 - appearance});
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
    if (open) {
      $('lm-context').value = state.context;
      syncGeneration(true);
    }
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
    if (clipboardMenu.contains(event.target)) return;
    if (!event.target.closest('#lm-settings, #lm-settings-toggle')) showSettings(false);
    if (!event.target.closest('#lm-prompts, #lm-prompts-toggle')) showPrompts(false);
  });
  $('lm-device-options').addEventListener('click', event => {
    const button = event.target.closest('[data-device]');
    if (!button || button.disabled) return;
    feedback('');
    post('lm-backend',{device:button.dataset.device});
  });
  $('lm-thinking-options').addEventListener('click', event => {
    const button = event.target.closest('[data-value]');
    if (!button || button.disabled) return;
    $('lm-thinking-options').querySelectorAll('[data-value]').forEach(option =>
      option.setAttribute('aria-pressed',String(option === button)));
  });
  $('lm-generation-form').addEventListener('submit', event => {
    event.preventDefault();
    if (!$('lm-generation-form').reportValidity()) return;
    feedback('');
    post('lm-generation',{
      temperature:Math.round(Number($('lm-temperature').value)*100),
      topP:Math.round(Number($('lm-top-p').value)*100),
      replyTokens:Number($('lm-reply-tokens').value),
      thinking:$('lm-thinking-options').querySelector('[aria-pressed="true"]').dataset.value
    });
  });
  $('lm-scan-gpus').addEventListener('click', () => post('lm-scan-gpus'));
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
  function showConfirmation([title,description,accept], onDecision) {
    if (dialog.open) return;
    dismissClipboardMenu();
    showSettings(false);
    showPrompts(false);
    $('lm-confirm-title').textContent = title;
    $('lm-confirm-description').textContent = description;
    $('lm-confirm-accept').textContent = accept;
    confirmation = onDecision;
    dialog.showModal();
  }
  function dismissConfirmation() {
    confirmation = null;
    if (dialog.open) dialog.close();
  }
  function decide(accepted) {
    const onDecision = confirmation;
    dismissConfirmation();
    onDecision?.(accepted);
  }
  dialog.addEventListener('submit', event => {
    event.preventDefault();
    decide(event.submitter === $('lm-confirm-accept'));
  });
  dialog.addEventListener('cancel', event => {
    event.preventDefault();
    decide(false);
  });
  $('lm-new').addEventListener('click', () => {
    if (active || state.busy) return;
    const description = messages.length ? 'This clears the current conversation. Your draft will be kept.' : 'Your draft will carry over.';
    showConfirmation(['Start a new chat?', description, 'New chat'], accepted => {
      if (!accepted || active || state.busy) return;
      messages = [];
      $('lm-messages').replaceChildren();
      feedback('');
      save();
      apply();
      focusEditor();
    });
  });
  $('lm-paste').addEventListener('mousedown', event => event.preventDefault());
  $('lm-paste').addEventListener('click', () => paste());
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
      if (dialog.open || document.activeElement?.matches('input[type=number],select')) return;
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
