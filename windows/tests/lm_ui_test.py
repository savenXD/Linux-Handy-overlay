"""Exercise the real LM UI with a disposable native-bridge fixture, no model download."""
import json
import os
from pathlib import Path
import shutil
import tempfile
from playwright.sync_api import expect, sync_playwright

ROOT = Path(__file__).resolve().parents[1]
BASE = dict(type='lm-state', phase='missing', model=False, running=False, busy=False,
            context=2048, downloaded=0, total=986048800, speed=0, detail='', error='',
            devicesScanned=True, device='auto', devices=[dict(id='Vulkan0', name='Intel Graphics', kind='integrated'),
                                                        dict(id='Vulkan1', name='NVIDIA Graphics', kind='dedicated')])
with tempfile.TemporaryDirectory(prefix='cronq-lm-ui-') as work, sync_playwright() as p:
    for source in (ROOT/'ui').iterdir():
        if source.is_file(): shutil.copy2(source,Path(work)/source.name)
    shutil.copy2(ROOT/'tests/ui_preview_host.js',Path(work)/'ui_preview_host.js')
    shutil.copy2(ROOT.parent/'shared/lab/index.html',Path(work)/'lab.html')
    html = Path(work)/'index.html'
    html.write_text(html.read_text().replace('<script src="cronq.js" defer>', '<script src="ui_preview_host.js" defer></script><script src="cronq.js" defer>'))
    browser = p.chromium.launch(executable_path=os.environ.get('CHROME_BIN','/usr/bin/google-chrome'), headless=True, args=['--no-sandbox'])
    page = browser.new_page(viewport=dict(width=360,height=640))
    errors = []
    page.on('pageerror',lambda error: errors.append(str(error)))
    page.goto(html.as_uri())
    def emit(**fields): page.evaluate('message=>window.__previewEmit(message)',dict(BASE,**fields))
    def event(kind): return page.evaluate('kind=>window.__previewEvents.filter(m=>m.type===kind).at(-1)',kind)
    page.locator('#hardware-entry').click()
    assert page.locator('#home').is_visible()
    page.locator('#hardware-entry').dblclick()
    assert page.locator('#hardware').is_visible() and event('hardware-scan')
    def hardware(**fields):
        base = dict(type='hardware-result', ram=15872, available=9600, disk=16000, threads=12,
                    emulated=False, cpu='Intel Core i7', gpu='Intel Graphics', vulkan=True)
        page.evaluate('m=>window.__previewEmit(m)', dict(base, **fields))
    hardware()
    assert page.locator('#hardware-pick').inner_text() == 'Qwen2.5-Coder 7B'
    assert page.locator('#hardware-models li').count() == 4
    assert 'Vulkan found Intel Graphics' in page.locator('#hardware-gpu').inner_text()
    page.locator('#hardware-refresh').click()
    hardware(ram=7900, available=4700, vulkan=False)
    assert page.locator('#hardware-pick').inner_text() == 'Qwen2.5-Coder 1.5B'
    assert 'Use CPU' in page.locator('#hardware-gpu').inner_text()
    hardware(ram=8100, available=5900)
    assert page.locator('#hardware-pick').inner_text() == 'Qwen3.5 2B'
    hardware(ram=32768, available=28000, threads=16)
    assert page.locator('#hardware-pick').inner_text() == 'Qwen2.5-Coder 7B'
    hardware(available=2000)
    assert page.locator('#hardware-pick').inner_text() == 'No comfortable fit right now'
    page.get_by_role('button', name='Open Local models').click()
    assert page.locator('#lm').is_visible()
    page.locator('#back').click()
    page.locator('#lm-entry').click()
    assert page.locator('#home').is_visible()
    page.locator('#lm-entry').dblclick()
    assert page.locator('#lm').is_visible() and event('lm-ready')
    page.get_by_role('button', name='Prompts', exact=True).click()
    page.get_by_role('button', name='Copy Complete notebook cells 4 and 5').click()
    copied = page.evaluate('window.__lastCopiedText')
    assert copied.startswith('Read all seven cells. Complete only Cells 4 and 5.\n\n')
    assert copied.endswith('and fulfils the purpose mentioned in cell 1')
    page.get_by_role('button', name='Add prompt').click()
    page.locator('#lm-prompt-name').fill('Review my code')
    page.locator('#lm-prompt-body').focus()
    page.evaluate('window.__clipboardText = "Review this code.\\nList two edge cases."')
    page.evaluate("window.__previewEmit({type:'lm-clipboard-action', action:'paste'})")
    assert page.locator('#lm-prompt-body').input_value()=='Review this code.\nList two edge cases.'
    page.get_by_role('button', name='Save prompt').click()
    assert page.locator('#lm-prompt-feedback').inner_text()=='Prompt saved.'
    page.get_by_role('button', name='Prompts', exact=True).click()
    page.locator('#lm-download').click()
    assert event('lm-download')
    emit(phase='downloading',busy=True,downloaded=493024400,speed=10000000)
    assert page.locator('#lm-progress-percent').inner_text()=='50.0%'
    assert 'remaining' in page.locator('#lm-progress-time').inner_text()
    page.locator('#lm-cancel-setup').click()
    assert event('lm-cancel')
    emit(downloaded=493024400)
    assert page.locator('#lm-download').inner_text()=='Resume Qwen download'
    emit(phase='verifying',busy=True,downloaded=986048800,detail='Verifying')
    assert page.locator('#lm-progress-area').is_hidden()
    emit(phase='testing',busy=True,model=True,running=True,detail='Testing')
    assert page.locator('#lm-send').is_disabled()
    emit(phase='ready',model=True,running=True,downloaded=986048800)
    assert page.locator('#lm-empty').is_visible()
    page.evaluate('m=>window.__previewEmit(m)',dict(type='lm-models',models=[dict(path='C:\\Models\\existing.gguf',name='Existing coder',source='Ollama')]))
    page.locator('#lm-model-select').select_option('C:\\Models\\existing.gguf')
    assert event('lm-select')['path']=='C:\\Models\\existing.gguf'
    page.locator('#lm-kill').click()
    assert event('lm-unload')
    emit(phase='downloaded',model=True,running=False,name='Existing coder',selected='C:\\Models\\existing.gguf',defaultModel=False)
    page.locator('#lm-run').click()
    assert event('lm-start')
    emit(phase='ready',model=True,running=True)
    page.locator('#lm-settings-toggle').click()
    expect(page.locator('#lm-gpu-availability')).to_have_text('GPU acceleration available · 2 Vulkan devices')
    assert page.locator('#lm-gpu-list li').all_text_contents()==['Intel Graphics (integrated)', 'NVIDIA Graphics (dedicated)']
    page.locator('#lm-scan-gpus').click()
    assert event('lm-scan-gpus')
    emit(phase='ready',model=True,running=True,devicesScanning=True)
    expect(page.locator('#lm-gpu-availability')).to_have_text('Checking for Vulkan GPUs…')
    assert page.locator('#lm-scan-gpus').is_disabled()
    emit(phase='ready',model=True,running=True)
    page.locator('#lm-benchmark').click()
    assert event('lm-benchmark')
    emit(phase='ready',model=True,running=True,backend='Vulkan',activeDevice='Vulkan0',
         comparison='Vulkan kept for this model and context.')
    expect(page.locator('#lm-active-device')).to_have_text('Running on Intel Graphics · Vulkan')
    assert page.locator('#lm-backend').inner_text().startswith('Vulkan kept')
    page.locator('#lm-device-options [data-device="Vulkan0"]').click()
    assert event('lm-backend')['device']=='Vulkan0'
    emit(phase='ready',model=True,running=True,backend='Vulkan',device='Vulkan0',activeDevice='Vulkan0')
    page.locator('#lm-device-options [data-device="Vulkan1"]').click()
    assert event('lm-backend')['device']=='Vulkan1'
    emit(phase='testing',model=True,running=True,busy=True,backend='Vulkan',device='Vulkan1',activeDevice='Vulkan1')
    assert page.locator('#lm-device-options [data-device]').evaluate_all('buttons => buttons.every(button => button.disabled)')
    assert page.locator('#lm-thinking-options [data-value]').evaluate_all('buttons => buttons.every(button => button.disabled)')
    expect(page.locator('#lm-active-device')).to_have_text('Checking model backend…')
    emit(phase='ready',model=True,running=True,backend='Vulkan',device='Vulkan1',activeDevice='Vulkan1')
    assert page.locator('#lm-device-options [data-device="Vulkan1"]').is_enabled()
    expect(page.locator('#lm-active-device')).to_have_text('Running on NVIDIA Graphics · Vulkan')
    emit(phase='ready',model=True,running=True,backend='CPU',device='Vulkan1',comparison='Using CPU. Vulkan timed out.')
    expect(page.locator('#lm-active-device')).to_have_text('Running on CPU')
    expect(page.locator('#lm-backend')).to_contain_text('Vulkan timed out')
    assert page.locator('#lm-benchmark').is_disabled()
    page.locator('#lm-device-options [data-device="cpu"]').click()
    assert event('lm-backend')['device']=='cpu'
    emit(phase='ready',model=True,running=True,backend='CPU',device='cpu',devices=[],
         graphicsAdapters=['Intel Graphics', 'NVIDIA Graphics'])
    expect(page.locator('#lm-gpu-availability')).to_contain_text('GPU acceleration unavailable')
    assert page.locator('#lm-gpu-list li').all_text_contents()==['Intel Graphics', 'NVIDIA Graphics']
    assert page.locator('#lm-device-options [data-device]').count()==2
    emit(phase='ready',model=True,running=True,backend='CPU',device='cpu',devices=[])
    expect(page.locator('#lm-gpu-availability')).to_contain_text('No supported Vulkan GPU found')
    page.locator('#lm-temperature').fill('0.75')
    page.locator('#lm-top-p').fill('0.85')
    page.locator('#lm-reply-tokens').fill('256')
    page.locator('#lm-thinking-options [data-value="off"]').click()
    assert page.locator('#lm-thinking-options [aria-pressed=true]').inner_text()=='No think'
    page.locator('#lm-generation-apply').click()
    assert event('lm-generation') == dict(type='lm-generation',temperature=75,topP=85,replyTokens=256,thinking='off')
    emit(phase='ready',model=True,running=True,temperature=75,topP=85,replyTokens=256,thinking='off')
    page.locator('#lm-settings-toggle').click()
    page.locator('#lm-settings-toggle').click()
    assert page.locator('#lm-temperature').input_value()=='0.75'
    assert page.locator('#lm-thinking-options [aria-pressed=true]').inner_text()=='No think'
    page.locator('#lm-rescan').click()
    assert event('lm-scan')
    assert page.locator('#lm-ram-estimate').count()==0
    page.locator('#lm-settings-browse').click()
    assert event('lm-browse')
    assert event('lm-add')['path'].endswith('browsed-model.gguf')
    page.locator('#lm-context').fill('8192')
    page.locator('#lm-context-apply').click()
    assert event('lm-context')['context']==8192
    emit(phase='ready',model=True,running=True,context=8192)
    page.locator('#lm-settings-toggle').click()
    large = 'def solve(x):\n\treturn x < 2  # 世界🙂\n' * 5000
    page.evaluate('text=>window.__clipboardText=text',large)
    page.locator('#lm-paste').click()
    assert page.locator('#prompt-textarea').input_value()==large
    assert page.locator('#prompt-textarea').evaluate('(e)=>e.scrollHeight>e.clientHeight && e.clientHeight<=161')
    page.locator('#lm-send').click()
    request = event('lm-send')
    assert json.loads(request['history'])[-1]['content']==large
    emit(phase='prefill',model=True,running=True,busy=True,context=8192)
    assert page.locator('#lm-status').inner_text()=='Reading'
    assert page.locator('#lm-thinking-options [data-value]').evaluate_all('buttons => buttons.every(button => button.disabled)')
    page.evaluate('m=>window.__previewEmit(m)',dict(type='lm-confirm-action',action='hide',requestId=42))
    assert page.get_by_role('dialog', name='Hide the overlay?').is_visible()
    page.keyboard.press('Escape')
    assert event('lm-confirm-response')['accepted'] is False
    page.evaluate('m=>window.__previewEmit(m)',dict(type='lm-confirm-action',action='hide',requestId=42))
    assert page.locator('#lm-confirm').is_hidden()
    assert page.locator('#lm-stop').is_visible()
    page.evaluate('m=>window.__previewEmit(m)',dict(type='lm-done',requestId=request['requestId'],ok=False,error='Context exceeded. Nothing was truncated.'))
    emit(phase='ready',model=True,running=True,context=8192,error='Context exceeded. Nothing was truncated.')
    assert page.locator('#lm-thinking-options [data-value="off"]').is_enabled()
    assert page.locator('#prompt-textarea').input_value()==large
    assert page.locator('.lm-message').count()==0
    assert 'Nothing was truncated' in page.locator('#lm-feedback').inner_text()
    # A paste over the explicit input limit must not replace or truncate the existing draft.
    page.evaluate('text=>window.__clipboardText=text','x'*1048577)
    page.locator('#lm-paste').click()
    assert page.locator('#prompt-textarea').input_value()==large
    page.locator('#prompt-textarea').fill('To be cleared')
    assert not page.locator('#lm-clear').is_hidden()
    page.locator('#lm-clear').click()
    assert page.locator('#prompt-textarea').input_value() == ''
    assert page.locator('#lm-clear').is_hidden()
    page.locator('#prompt-textarea').fill('Write a hello function')
    page.locator('#prompt-textarea').press('Shift+Enter')
    assert page.locator('#prompt-textarea').input_value().endswith('\n')
    page.locator('#prompt-textarea').press('Enter')
    request = event('lm-send')
    emit(phase='generating',busy=True,model=True,running=True,context=8192)
    page.evaluate('m=>window.__previewEmit(m)',dict(type='lm-delta',requestId=request['requestId'],text='<think>\nPlan the example.'))
    expect(page.locator("#lm-status")).to_have_text("Thinking")
    camouflage = page.get_by_role('button', name='Camouflage', exact=True)
    camouflage.click()
    expect(camouflage).to_have_attribute('aria-pressed', 'true')
    assert event('appearance')['mode'] == 3
    for selector in ('#lm', '.lm-message[data-role=user]', '.lm-composer', '#lm-model-select'):
        expect(page.locator(selector)).to_have_css('background-color', 'rgba(0, 0, 0, 0)')
    page.locator('.lm-reasoning summary').click()
    reasoning = page.locator('.lm-reasoning pre')
    expect(reasoning).to_have_css('color', 'rgb(255, 255, 255)')
    point = reasoning.evaluate("""el => {
      const range = document.createRange();
      range.setStart(el.firstChild, 0);
      range.setEnd(el.firstChild, 8);
      const selection = window.getSelection();
      selection.removeAllRanges();
      selection.addRange(range);
      const rect = range.getBoundingClientRect();
      return {x:rect.x + rect.width / 2, y:rect.y + rect.height / 2};
    }""")
    page.evaluate('m=>window.__previewEmit(m)',dict(type='lm-delta',requestId=request['requestId'],text=' Check the result.'))
    expect(reasoning).to_contain_text('Check the result.')
    assert page.evaluate('window.getSelection().toString()') == 'Plan the'
    page.mouse.click(point['x'], point['y'], button='right')
    page.locator('#lm-context-copy').click()
    assert page.evaluate('window.__lastCopiedText') == 'Plan the'
    page.locator('.lm-message[data-role=assistant] .lm-message-copy').click()
    assert page.evaluate('window.__lastCopiedText') == 'Plan the example. Check the result.'
    page.evaluate('window.__previewState({appearance:2})')
    expect(reasoning).to_have_css('color', 'rgb(0, 0, 0)')
    page.locator('#prompt-textarea').fill('Keep this')
    page.locator('#prompt-textarea').click(button='right')
    assert page.locator('#lm-context-copy').is_disabled()
    page.evaluate('window.__clipboardText = "Pasted draft"')
    page.locator('#prompt-textarea').evaluate('el => el.select()')
    page.locator('#lm-context-paste').click()
    assert page.locator('#prompt-textarea').input_value() == 'Pasted draft'
    page.locator('#prompt-textarea').fill('')
    camouflage.click()
    expect(camouflage).to_have_attribute('aria-pressed', 'false')
    expect(page.locator('#lm')).to_have_css('background-color', 'rgb(255, 255, 255)')
    page.evaluate('m=>window.__previewEmit(m)',dict(type='lm-confirm-action',action='leave',requestId=43))
    page.get_by_role('button', name='Leave chat', exact=True).click()
    assert event('lm-confirm-response') == dict(type='lm-confirm-response',requestId=43,accepted=True)
    reasoning.evaluate("""el => {
      const range = document.createRange();
      range.setStart(el.firstChild, 0);
      range.setEnd(el.firstChild, 8);
      const selection = window.getSelection();
      selection.removeAllRanges();
      selection.addRange(range);
    }""")
    reply = '</think>Here is **Python**:\n\n> Note: offline CPU\n\n- Step 1\n- Step 2\n\n```python\ndef hello():\n    return "世界🙂"\n```\n\n<img src=x onerror=alert(1)>'
    for piece in [reply[:17],reply[17:49],reply[49:]]:
        page.evaluate('m=>window.__previewEmit(m)',dict(type='lm-delta',requestId=request['requestId'],text=piece))
    page.evaluate('m=>window.__previewEmit(m)',dict(type='lm-done',requestId=request['requestId'],ok=True))
    emit(phase='ready',model=True,running=True,context=8192)
    assert page.locator('.lm-reasoning').count()==1
    assert reasoning.is_visible() and page.evaluate('window.getSelection().toString()') == 'Plan the'
    assert page.locator('.lm-code code').inner_text()=='def hello():\n    return "世界🙂"'
    assert page.locator('.lm-quote').count() >= 1
    assert page.locator('.lm-list li').count() >= 2
    assert page.locator('#lm-messages img').count()==0
    page.locator('.lm-code button').click()
    assert page.evaluate('window.__lastCopiedText')=='def hello():\n    return "世界🙂"'
    # A new draft remains editable while generation is in progress.
    page.locator('#prompt-textarea').fill('Continue')
    page.locator('#lm-send').click()
    request = event('lm-send')
    emit(phase='generating',busy=True,model=True,running=True,context=8192)
    page.locator('#prompt-textarea').fill('My next question')
    page.locator('#lm-stop').click()
    assert event('lm-cancel')
    page.evaluate('m=>window.__previewEmit(m)',dict(type='lm-done',requestId=request['requestId'],ok=False,cancelled=True))
    emit(phase='ready',model=True,running=True,context=8192)
    assert page.locator('#prompt-textarea').input_value()=='My next question'
    output = ROOT/'build-mingw/ui-qa'
    output.mkdir(parents=True,exist_ok=True)
    for width,height in [(260,180),(360,280),(360,640),(800,600)]:
        page.set_viewport_size(dict(width=width,height=height))
        page.wait_for_timeout(80)
        assert page.locator('#lm-send').is_visible()
        assert page.evaluate('document.documentElement.scrollWidth<=innerWidth')
        assert page.locator('.lm-toolbar').evaluate('(e)=>e.scrollWidth<=e.clientWidth')
        assert page.locator('#lm-model-select').evaluate('(e)=>e.clientWidth>=55')
        assert page.locator('#prompt-textarea').evaluate('(e)=>{const r=e.getBoundingClientRect();return r.top>=0 && r.bottom<=innerHeight}')
        if height>=600: page.screenshot(path=str(output/f'lm-chat-{width}.png'))
        camouflage.click()
        assert page.locator('.lm-toolbar').evaluate('(e)=>e.scrollWidth<=e.clientWidth')
        assert page.locator('#lm-model-select').evaluate('(e)=>e.clientWidth>=55')
        assert page.locator('#prompt-textarea').evaluate('(e)=>{const r=e.getBoundingClientRect();return r.top>=0 && r.bottom<=innerHeight}')
        camouflage.click()
    # Persistent history and draft survive a renderer reload.
    page.wait_for_timeout(350)
    page.reload()
    page.locator('#lm-entry').dblclick()
    emit(phase='ready',model=True,running=True,context=8192)
    assert page.locator('#prompt-textarea').input_value()=='My next question'
    assert page.locator('.lm-code code').count()==1
    page.get_by_role('button', name='Prompts', exact=True).click()
    page.get_by_role('button', name='Copy Review my code').click()
    assert page.evaluate('window.__lastCopiedText')=='Review this code.\nList two edge cases.'
    page.get_by_role('button', name='Prompts', exact=True).click()
    page.locator('#lm-new').click()
    assert page.get_by_role('dialog', name='Start a new chat?').is_visible()
    page.locator('#lm-confirm-cancel').click()
    assert page.locator('.lm-message').count()==2
    page.locator('#lm-new').click()
    page.locator('#lm-confirm-accept').click()
    assert page.locator('.lm-message').count()==0
    assert page.locator('#prompt-textarea').input_value()=='My next question'
    assert not errors,errors
    browser.close()
    print('lm_ui_test: all checks passed')
