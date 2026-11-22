"""Real Chromium/CDP guard check; native WebView2 acceptance remains separate."""
from pathlib import Path
import re
from playwright.sync_api import sync_playwright
source=(Path(__file__).parents[1]/'src/chat_view.cpp').read_text()
script=re.search(r'constexpr wchar_t kTypingGuard\[\] = LR"JS\((.*?)\)JS";', source, re.S).group(1)
with sync_playwright() as playwright:
    browser=playwright.chromium.launch(headless=True)
    page=browser.new_page()
    page.set_content('<input id="a"><input id="b"><div id="c" contenteditable="true"></div>')
    page.evaluate(script)
    page.locator('#a').focus()
    page.evaluate('()=>{const s=window.__cronqInputLease;s.bound=document.activeElement;s.ready=true;s.lease=1;}')
    page.keyboard.type('abc')
    assert page.input_value('#a')=='abc'
    page.locator('#b').focus()
    page.keyboard.type('stale')
    assert page.input_value('#b')=='' and page.input_value('#a')=='abc'
    page.evaluate('()=>{const s=window.__cronqInputLease;s.bound=document.activeElement;s.ready=true;}')
    page.keyboard.type('new')
    assert page.input_value('#b')=='new'
    page.evaluate('()=>{document.querySelector("#b").outerHTML="<input id=b>";}')
    page.locator('#b').focus()
    page.keyboard.type('old-node')
    assert page.input_value('#b')==''
    page.locator('#c').focus()
    page.evaluate('()=>{const s=window.__cronqInputLease;s.bound=document.activeElement;s.ready=true;}')
    page.keyboard.type('composer')
    assert page.locator('#c').inner_text()=='composer'
    page.locator('#a').focus()
    page.keyboard.insert_text('late beforeinput')
    assert page.input_value('#a')=='abc'
    page.add_init_script(script)
    page.evaluate("""async()=>{const f=document.createElement('iframe');f.id='nested-frame';f.srcdoc='<input id=nested>';const loaded=new Promise(r=>f.onload=r);document.body.append(f);await loaded;}""")
    frame=page.frame_locator('#nested-frame')
    frame.locator('input').focus()
    page.keyboard.type('stale-to-frame')
    assert frame.locator('input').input_value()==''
    browser.close()
print('PASS real Chromium: bound editor, field change, rebind, node replacement, contenteditable beforeinput and unbound-frame guards')
