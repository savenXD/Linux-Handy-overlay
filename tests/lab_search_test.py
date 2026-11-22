"""Offline keyword/semantic ranking, compact UI, typing bridge, and code-paste checks."""
import json,os,re,shutil,tempfile
from pathlib import Path
from playwright.sync_api import sync_playwright
ROOT=Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory(prefix='cronq-search-') as folder,sync_playwright() as p:
    work=Path(folder)
    for src in (ROOT/'windows/ui').iterdir():
        if src.is_file():shutil.copy2(src,work/src.name)
    shutil.copy2(ROOT/'shared/lab/index.html',work/'lab.html')
    shutil.copy2(ROOT/'windows/tests/ui_preview_host.js',work/'ui_preview_host.js')
    index=work/'index.html';index.write_text(index.read_text().replace('<script src="cronq.js" defer>','<script src="ui_preview_host.js" defer></script><script src="cronq.js" defer>'))
    browser=p.chromium.launch(executable_path=os.environ.get('CHROME_BIN','/usr/bin/google-chrome'),headless=True,args=['--no-sandbox','--allow-file-access-from-files'])
    context=browser.new_context(offline=True,viewport=dict(width=360,height=640))
    page=context.new_page();errors=[];remote=[]
    page.on('pageerror',lambda e:errors.append(str(e)))
    page.on('request',lambda r:remote.append(r.url) if r.url.startswith(('http:','https:')) else None)
    page.goto(index.as_uri());page.locator('#lab-entry').dblclick()
    f=page.frame_locator('#lab-frame');f.locator('.problem').first.wait_for()
    assert f.locator('#library h1').inner_text()=='Lab page'
    assert f.locator('input[value=keyword]').is_checked()
    assert f.locator('.ready-label,.open-arrow').count()==0
    assert f.locator('.problem').first.bounding_box()['height']<100
    def results(query,mode='keyword'):
        return f.locator('body').evaluate('(e,[q,m])=>(window.__testSearch||(window.__testSearch=window.LabSearch.create(JSON.parse(document.getElementById("lab-data").textContent))))(q,m).map(r=>r.problem.id)',[query,mode])
    # Each whole original and solved cell can be found, even if multiple scaffolds match.
    manifest=json.loads((ROOT/'shared/lab/problems.json').read_text())
    for item in manifest:
        id=item['id'];assert results(item['title'])[0]==id
        assert results(id+'.ipynb')[0]==id
        for version in ('original','solved'):
            n=json.loads((ROOT/'shared/lab/notebooks'/(id+'.'+version+'.ipynb')).read_text())
            for cell in n['cells']:
                source=''.join(cell['source'])
                if source.strip():assert id in results(source),(id,version)
    assert results('sOlAr   HoMe\nBaTtErY')==['Category12_Problem02']
    assert not results('vacuum dirty room')
    paraphrases={
        'vacuum dirty room':'Category03_Problem01',
        'auction for medical drone suppliers':'Category10_Problem01',
        'remove dominated strategies Nash equilibrium':'Category06_Problem01',
        'chase an escaping opponent':'Category08_Problem01',
        'frozen floor robot can slide sideways':'Category11_Problem01',
        'give green light to longest waiting road':'Category09_Problem02',
        'two robots assign different warehouse tasks':'Category07_Problem01',
        'bird flaps through pipe openings':'Category05_Problem01',
        'charge cheaply and discharge at peak electricity prices':'Category12_Problem01',
        'keep solar electricity in storage':'Category12_Problem02',
    }
    for query,id in paraphrases.items():assert results(query,'semantic')[0]==id,(query,results(query,'semantic'))
    assert not results('zzzzxyunknown','semantic')
    renamed='''def learn(self, position, move, payoff, destination, finished):
    target = payoff
    if not finished:
        target += self.discount * float(np.max(self.values[destination]))
    previous = self.values[position, move]
    self.values[position, move] = previous + self.rate * (target - previous)
'''
    ranked=results(renamed,'semantic')
    assert 'Category04_Problem01' in ranked,ranked
    query=f.locator('#problem-search');query.fill('vacuum dirty room')
    f.locator('#empty-search').wait_for(state='visible')
    f.locator('input[value=semantic]').check()
    f.locator('#empty-search').wait_for(state='hidden')
    assert f.locator('.problem').first.locator('.problem-title').inner_text()=='Reflex Cleaning Robot'
    f.locator('.problem').first.click();f.locator('#all-problems').click()
    assert query.input_value()=='vacuum dirty room'
    assert f.locator('input[value=semantic]').is_checked()
    query.fill('<script>alert(1)</script>')
    f.locator('#empty-search').wait_for(state='visible')
    f.locator('#clear-search').click()
    assert f.locator('.problem').count()==20
    assert query.input_value()==''
    # The actual iframe emits explicit typing requests and releases them on blur.
    page.wait_for_function("()=>window.__previewEvents.some(m=>m.type==='lab-search-typing'&&m.active===true)")
    query.press('Escape')
    page.wait_for_function("()=>window.__previewEvents.filter(m=>m.type==='lab-search-typing').at(-1)?.active===false")
    # Exercise the Windows typing lease against the same-origin iframe with CDP keys.
    cpp=(ROOT/'windows/src/chat_view.cpp').read_text()
    guard=re.search(r'constexpr wchar_t kTypingGuard\[\] = LR"JS\((.*?)\)JS";',cpp,re.S).group(1)
    prepare=re.search(r'std::wstring script = std::wstring\(kTypingGuard\) \+ LR"JS\((.*?)\)JS";',cpp,re.S).group(1)
    query.focus();page.evaluate(guard+prepare)
    assert page.evaluate("window.__cronqInputLease.bound===document.getElementById('lab-frame')"),page.evaluate("({active:document.activeElement.id,bound:window.__cronqInputLease.bound?.id,inner:document.getElementById('lab-frame').contentDocument.activeElement.id,hidden:document.getElementById('lab').hidden,lease:window.__cronqInputLease.ready})")
    cdp=context.new_cdp_session(page)
    cdp.send('Input.dispatchKeyEvent',dict(type='keyDown',key='z',code='KeyZ',windowsVirtualKeyCode=90,text='z'))
    cdp.send('Input.dispatchKeyEvent',dict(type='keyUp',key='z',code='KeyZ',windowsVirtualKeyCode=90))
    assert query.input_value()=='z',(query.input_value(),page.evaluate("({outer:document.activeElement.id,inner:document.getElementById('lab-frame').contentDocument.activeElement.id,ready:window.__cronqInputLease.ready})"))
    # Copy, cut and paste use native messages, including multiline external text.
    page.evaluate("window.__clipboardText='def example():\\n    return \"ε\"'")
    query.evaluate('e=>e.select()');query.press('Control+v')
    page.wait_for_function("()=>window.__previewEvents.some(m=>m.type==='lab-paste')")
    assert query.input_value()=='def example():\n    return "ε"'
    query.press('Control+a');query.press('Control+c')
    page.wait_for_function("()=>window.__lastCopiedText?.includes('def example')")
    query.press('Control+x')
    query.wait_for(state='visible');page.wait_for_timeout(100)
    assert query.input_value()==''
    page.evaluate("window.__clipboardText='Solar Home Battery'")
    f.locator('#paste-search').click();page.wait_for_timeout(100)
    assert query.input_value()=='Solar Home Battery'
    # Restore and check both palettes and narrow/fullscreen layout.
    query.fill('');query.dispatch_event('input');query.evaluate('e=>e.blur()')
    for width,height in [(260,180),(360,640),(1024,768),(1920,1080)]:
        page.set_viewport_size(dict(width=width,height=height))
        assert f.locator('body').evaluate('e=>e.scrollWidth<=innerWidth'),width
        assert f.locator('#problem-search').bounding_box()['width']<=width
    page.set_viewport_size(dict(width=360,height=640))
    artifacts=ROOT/'windows/build-mingw/lab-qa';artifacts.mkdir(parents=True,exist_ok=True)
    page.screenshot(path=str(artifacts/'search-compact-360.png'))
    assert not errors,errors
    assert not remote,remote
    browser.close()
print('lab_search_test: exact original/solved cells, semantic paraphrases and renamed code, compact cards, offline UI and typing bridge passed')
