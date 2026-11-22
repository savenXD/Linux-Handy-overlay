"""Offline reader and Windows-shell bridge checks in Chromium. No network server."""
import json,os,shutil,tempfile
from pathlib import Path
from playwright.sync_api import sync_playwright
ROOT=Path(__file__).resolve().parents[1]
solved=json.loads((ROOT/'shared/lab/notebooks/Category01_Problem01.solved.ipynb').read_text())
artifacts=ROOT/'windows/build-mingw/lab-qa';artifacts.mkdir(parents=True,exist_ok=True)
with tempfile.TemporaryDirectory(prefix='cronq-lab-browser-') as folder,sync_playwright() as p:
    work=Path(folder)
    for src in (ROOT/'windows/ui').iterdir():
        if src.is_file():shutil.copy2(src,work/src.name)
    shutil.copy2(ROOT/'shared/lab/index.html',work/'lab.html')
    shutil.copy2(ROOT/'windows/tests/ui_preview_host.js',work/'ui_preview_host.js')
    index=work/'index.html';index.write_text(index.read_text().replace('<script src="cronq.js" defer>','<script src="ui_preview_host.js" defer></script><script src="cronq.js" defer>'))
    browser=p.chromium.launch(executable_path=os.environ.get('CHROME_BIN','/usr/bin/google-chrome'),headless=True,args=['--no-sandbox'])
    context=browser.new_context(offline=True,viewport=dict(width=360,height=640))
    page=context.new_page();errors=[];remote=[]
    page.on('pageerror',lambda e:errors.append(str(e)))
    page.on('request',lambda r:remote.append(r.url) if r.url.startswith(('http:','https:')) else None)
    page.goto(index.as_uri());page.locator('#lab-entry').click();assert page.locator('#home').is_visible()
    page.locator('#lab-entry').dblclick();page.wait_for_function("document.getElementById('lab').hidden===false")
    frame=page.frame_locator('#lab-frame');frame.locator('.problem.ready').first.wait_for()
    assert page.locator('#mode').is_disabled()
    assert frame.locator('.problem').count()==20
    assert frame.locator('.problem:disabled').count()==0
    for w,h in [(260,180),(360,640),(1024,768),(1920,1080)]:
        page.set_viewport_size(dict(width=w,height=h));page.wait_for_timeout(100)
        assert frame.locator('body').evaluate('(e)=>e.scrollWidth<=innerWidth'),('library overflow',w)
        if w in (360,1024):page.screenshot(path=str(artifacts/f'library-{w}.png'))
    page.set_viewport_size(dict(width=360,height=640));frame.locator('.problem.ready').first.click()
    assert frame.locator('#original,#wrap').count()==0
    assert frame.locator('.cell').count()==7
    assert frame.locator('.copy-cell svg').count()==7
    assert frame.locator('.copy-cell').all_text_contents()==['']*7
    assert frame.locator('.cell:has(.added)').count()==2
    assert frame.locator('.cell[data-cell="4"] .code-line.added').count()==3
    assert frame.locator('.cell[data-cell="5"] .code-line.added').count()==7
    for i in range(1,8):
        block=frame.locator(f'.cell[data-cell="{i}"]');button=block.locator('.copy-cell');button.click()
        expected=''.join(solved['cells'][i-1]['source'])
        page.wait_for_function('s=>window.__lastCopiedText===s',arg=expected)
        assert button.get_attribute('data-copy-state')=='success'
        assert button.locator('svg').count()==1
        assert button.inner_text()==''
        if i>1:assert block.locator('.line-text').all_text_contents()==expected.splitlines()
    block=frame.locator('.cell[data-cell="4"]');block.locator('.copy-solution').click()
    page.wait_for_function("()=>window.__lastCopiedText?.startsWith('        if random.random()')")
    assert 'class QLearningAgent' not in page.evaluate('window.__lastCopiedText')
    frame.locator('#relevant').click()
    assert frame.locator('#relevant').get_attribute('aria-checked')=='true'
    assert frame.locator('.cell').evaluate_all("cells=>cells.map(c=>c.dataset.cell)")==['1','4','5']
    assert frame.locator('.code-line.added').count()==10
    assert frame.locator('.copy-cell svg').count()==3
    assert frame.locator('.copy-solution').count()==2
    frame.locator('.cell[data-cell="5"] .copy-cell').click()
    page.wait_for_function('s=>window.__lastCopiedText===s',arg=''.join(solved['cells'][4]['source']))
    frame.locator('#relevant').click()
    assert frame.locator('.cell').count()==7
    frame.locator('#relevant').click()
    for w,h in [(260,180),(360,640),(1024,768),(1920,1080)]:
        page.set_viewport_size(dict(width=w,height=h));page.wait_for_timeout(80)
        assert frame.locator('body').evaluate('(e)=>e.scrollWidth<=innerWidth'),('notebook overflow',w)
        if w<=360:
            bounds=frame.locator('.cell').first.bounding_box()
            assert bounds['width']>=w-14,(w,bounds)
        if w in (360,1024):
            frame.locator('.cell[data-cell="4"]').scroll_into_view_if_needed()
            page.screenshot(path=str(artifacts/f'solution-{w}.png'))
    # Every notebook is reachable and preserves its full cell count, including the nine-cell game.
    frame.locator('#relevant').click()  # back to all cells
    frame.locator('#all-problems').click()
    manifest=json.loads((ROOT/'shared/lab/problems.json').read_text())
    for index,problem in enumerate(manifest):
        frame.locator('.problem.ready').nth(index).click()
        notebook=json.loads((ROOT/'shared/lab/notebooks'/(problem['id']+'.solved.ipynb')).read_text())
        assert frame.locator('#problem-title').inner_text()==problem['title']
        assert frame.locator('#problem-number').text_content()==f'Problem {index+1:02d} / 20'
        assert frame.locator('.cell').count()==len(notebook['cells'])
        changed=frame.locator('.cell:has(.copy-solution)').evaluate_all("cells=>cells.map(c=>c.dataset.cell)")
        assert changed==(['4','5','6','7'] if index==8 else ['4','5'])
        for cell_index,cell in enumerate(notebook['cells'],1):
            block=frame.locator(f'.cell[data-cell="{cell_index}"]')
            expected=''.join(cell['source'])
            block.locator('.copy-cell').click()
            page.wait_for_function('s=>window.__lastCopiedText===s',arg=expected)
            if cell['cell_type']=='code':assert block.locator('.line-text').all_text_contents()==expected.splitlines()
            if str(cell_index) in changed:
                added=block.locator('.added .line-text').all_text_contents()
                block.locator('.copy-solution').click()
                page.wait_for_function('s=>window.__lastCopiedText===s',arg='\n'.join(added)+'\n')
        frame.locator('#relevant').click()
        assert frame.locator('.cell').evaluate_all("cells=>cells.map(c=>c.dataset.cell)")==['1']+changed
        for width,height in [(260,180),(360,640),(1024,768),(1920,1080)]:
            page.set_viewport_size(dict(width=width,height=height))
            assert frame.locator('body').evaluate('(e)=>e.scrollWidth<=innerWidth'),(problem['id'],width)
            if width<=360:assert frame.locator('.cell').first.bounding_box()['width']>=width-14
        frame.locator('#relevant').click()
        frame.locator('#all-problems').click()
    page.set_viewport_size(dict(width=360,height=640))
    frame.locator('.problem.ready').first.click()
    frame.locator('#relevant').click()
    # The local reader follows the overlay's light palette as well.
    page.evaluate("window.__previewState({app:'lab',appearance:1,palette:{light:true,background:'#ffffff',surface:'#f3f3f3',raised:'#dddddd',text:'#000000',muted:'#606060',border:'#bbbbbb'}})")
    frame.locator('html[data-light=true]').wait_for()
    frame.locator('.cell[data-cell="5"]').scroll_into_view_if_needed()
    page.screenshot(path=str(artifacts/'solution-light.png'))
    # Footer back travels detail -> library -> Home through the native bridge.
    page.evaluate("window.chrome.webview.postMessage({type:'nav',app:'home'})")
    page.locator('#lab-entry').dblclick();frame.locator('#all-problems').click()
    frame.locator('.problem.ready').first.click()
    page.evaluate("window.__previewState({app:'lab'})")
    # Simulate the UI-owned message emitted by native Back.
    page.evaluate("document.getElementById('lab-frame').contentWindow.postMessage({scope:'cronq-lab',type:'back'},'*')")
    frame.locator('#library').wait_for(state='visible')
    assert not remote,remote
    assert not errors,errors
    browser.close()
print('lab_ui_test: offline rendering, entry, all 20 solved notebooks, variable cells, relevant filtering, exact block/solution copy and responsive layouts passed')
