"""Exercise the real LM UI with a disposable native-bridge fixture, no model download."""
import json
import os
from pathlib import Path
import shutil
import tempfile
from playwright.sync_api import sync_playwright

ROOT = Path(__file__).resolve().parents[1]
BASE = dict(type='lm-state', phase='missing', model=False, running=False, busy=False,
            context=2048, downloaded=0, total=986048800, speed=0, detail='', error='')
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
    page.locator('#lm-entry').click()
    assert page.locator('#home').is_visible()
    page.locator('#lm-entry').dblclick()
    assert page.locator('#lm').is_visible() and event('lm-ready')
    page.locator('#lm-download').click()
    assert event('lm-download')
    emit(phase='downloading',busy=True,downloaded=493024400,speed=10000000)
    assert page.locator('#lm-progress-percent').inner_text()=='50.0%'
    assert 'remaining' in page.locator('#lm-progress-time').inner_text()
    page.locator('#lm-cancel-setup').click()
    assert event('lm-cancel')
    emit(downloaded=493024400)
    assert page.locator('#lm-download').inner_text()=='Resume download'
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
    page.locator('#lm-rescan').click()
    assert event('lm-scan')
    page.locator('#lm-settings-toggle').click()
    page.locator('.lm-preset-btn[data-context="4096"]').click()
    assert event('lm-context')['context']==4096
    assert 'GB RAM' in page.locator('#lm-ram-estimate').inner_text()
    page.locator('#lm-browse').click()
    assert event('lm-browse')
    assert event('lm-add')['path']=='C:\\Models\\browsed-model.gguf'
    page.locator('#lm-context').fill('8192')
    page.locator('#lm-context-apply').click()
    assert event('lm-context')['context']==8192
    page.locator('#lm-model-path').fill('C:\\Models\\another.gguf')
    page.locator('#lm-add').click()
    assert event('lm-add')['path']=='C:\\Models\\another.gguf'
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
    page.evaluate('m=>window.__previewEmit(m)',dict(type='lm-done',requestId=request['requestId'],ok=False,error='Context exceeded. Nothing was truncated.'))
    emit(phase='ready',model=True,running=True,context=8192,error='Context exceeded. Nothing was truncated.')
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
    reply = 'Here is **Python**:\n\n> Note: offline CPU\n\n- Step 1\n- Step 2\n\n```python\ndef hello():\n    return "世界🙂"\n```\n\n<img src=x onerror=alert(1)>'
    for piece in [reply[:17],reply[17:49],reply[49:]]:
        page.evaluate('m=>window.__previewEmit(m)',dict(type='lm-delta',requestId=request['requestId'],text=piece))
    page.evaluate('m=>window.__previewEmit(m)',dict(type='lm-done',requestId=request['requestId'],ok=True))
    emit(phase='ready',model=True,running=True,context=8192)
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
        assert page.locator('#prompt-textarea').evaluate('(e)=>{const r=e.getBoundingClientRect();return r.top>=0 && r.bottom<=innerHeight}')
        if height>=600: page.screenshot(path=str(output/f'lm-chat-{width}.png'))
    # Persistent history and draft survive a renderer reload.
    page.wait_for_timeout(350)
    page.reload()
    page.locator('#lm-entry').dblclick()
    emit(phase='ready',model=True,running=True,context=8192)
    assert page.locator('#prompt-textarea').input_value()=='My next question'
    assert page.locator('.lm-code code').count()==1
    page.locator('#lm-new').click()
    assert page.locator('.lm-message').count()==0
    assert page.locator('#prompt-textarea').input_value()=='My next question'
    assert not errors,errors
    browser.close()
    print('lm_ui_test: all checks passed')
