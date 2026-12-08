"""Exercise the bundled COI bank, offline UI, and WebView keyboard binding."""

import os
import re
import shutil
import tempfile
from pathlib import Path

from playwright.sync_api import sync_playwright


ROOT = Path(__file__).resolve().parents[1]


with tempfile.TemporaryDirectory(prefix="coi-test-") as directory, sync_playwright() as playwright:
    work = Path(directory)
    shutil.copytree(ROOT / "windows/ui", work, dirs_exist_ok=True)
    shutil.copy2(ROOT / "windows/tests/ui_preview_host.js", work)
    index = work / "index.html"
    index.write_text(index.read_text(encoding="utf-8").replace(
        '<script src="cronq.js" defer>',
        '<script src="ui_preview_host.js" defer></script><script src="cronq.js" defer>',
    ), encoding="utf-8")
    browser = playwright.chromium.launch(
        executable_path=os.environ.get("CHROME_BIN", "/usr/bin/google-chrome"),
        headless=True,
        args=["--no-sandbox"],
    )
    context = browser.new_context(offline=True, viewport={"width": 360, "height": 280})
    page = context.new_page()
    errors = []
    remote = []
    page.on("pageerror", lambda error: errors.append(str(error)))
    page.on("request", lambda request: remote.append(request.url) if request.url.startswith(("http:", "https:")) else None)
    page.goto(index.as_uri())
    entry = page.get_by_role("button", name="404", exact=True)
    entry.click()
    assert not page.locator("#coi").is_visible()
    entry.dblclick()
    field = page.get_by_role("searchbox")
    assert field.evaluate("el => el === document.activeElement")
    assert page.evaluate("window.__previewEvents.some(m => m.type === 'coi-focus' && m.active)")
    assert page.locator("#coi input").count() == 1

    def search(words):
        field.fill(words)
        return page.locator(".coi-card").evaluate_all(
            "cards => cards.map(card => [...card.children].map(el => el.textContent).join('\\n'))"
        )

    # Query words can come from different fields, including wrong choices.
    mixed = search("referendum remove impeachment")
    assert mixed == ["Parliament can remove the President through:\nAnswer: Impeachment"], mixed
    assert search("IMPEACHMENT, referendum REMOVE") == mixed
    assert search("referendum remove impeach") == mixed
    assert search("opinions newspaper articles media posts") == [
        "Which of the following is a primary source of law in India?\nAnswer: Acts of Parliament",
    ]
    duplicate = search("judge removed constitutionally")
    assert len(duplicate) == 1 and duplicate[0].startswith("A Supreme Court judge can be removed by:")
    assert "The President issues the removal order after an address by each House" in duplicate[0]
    assert "No prior permission is required under Article 368(2)" in search("prior permission amendment bill")[0]
    assert any("War, External aggression, Armed rebellion" in card for card in search("grounds war rebellion"))
    assert search("consumer dispute protection") == [
        "Consumer disputes in India are primarily dealt with under the:\nAnswer: Consumer Protection Act, 2019",
    ]
    education = ["The Right to Education is guaranteed under-\nAnswer: Article 21A"]
    assert search("article 21 a education") == search("education 21-A article") == education
    assert not search("election article 999")
    assert search("election commission NOT municipal") == [
        "The Election Commission of India does NOT conduct elections to:\nAnswer: Municipal Corporations",
    ]
    assert search("referendum remove xyzabc") == mixed
    assert page.get_by_role("status").inner_text() == "Closest matches (2 of 3 words)."
    assert not search("nonexistentword xyzzzz")
    assert page.get_by_role("status").inner_text() == "No matching questions."

    # Every imported question and answer is reachable through the production search UI.
    missing = page.evaluate("""() => {
      const query = document.getElementById('coi-query');
      const input = new Event('input');
      const normalize = text => text.toLowerCase().replace(/[^a-z0-9]+/g, ' ').trim();
      return coiBank.flatMap(row => {
        query.value = row.question;
        query.dispatchEvent(input);
        const answer = row.answerOverride || row.options[row.keyedOption];
        const found = [...document.querySelectorAll('.coi-card')].some(card =>
          card.childElementCount === 2 && normalize(card.firstElementChild.textContent) === normalize(row.question) &&
          card.lastElementChild.textContent.startsWith('Answer: ' + answer));
        return found ? [] : [[row.source, row.number]];
      });
    }""")
    assert not missing, missing

    for width, height in [(260, 180), (360, 280), (360, 640)]:
        page.set_viewport_size({"width": width, "height": height})
        assert len(search("constitution")) > 10
        results = page.locator("#coi-results")
        assert results.evaluate("el => el.clientHeight > 0 && el.scrollHeight > el.clientHeight && el.scrollWidth <= el.clientWidth")
        field.press("PageDown")
        assert results.evaluate("el => el.scrollTop > 0")
        field.press("PageUp")
        assert results.evaluate("el => el.scrollTop === 0")
        results.evaluate("el => el.scrollTop = el.scrollHeight")
        assert results.evaluate("el => el.scrollTop > 0")
        assert field.is_visible()
        if height == 180:
            back = page.get_by_role("button", name="Back", exact=True)
            field_box, back_box = field.bounding_box(), back.bounding_box()
            assert abs((field_box["y"] + field_box["height"] / 2) - (back_box["y"] + back_box["height"] / 2)) <= 2
            assert results.bounding_box()["height"] >= 90
        field.press("Escape")
        assert field.input_value() == ""

    # Use the actual WebView binding script and feed a key through Chromium's protocol.
    code = (ROOT / "windows/src/chat_view.cpp").read_text(encoding="utf-8")
    guard = re.search(r'constexpr wchar_t kTypingGuard\[\] = LR"JS\((.*?)\)JS";', code, re.S)[1]
    prepare = re.search(r'std::wstring script = std::wstring\(kTypingGuard\) \+ LR"JS\((.*?)\)JS";', code, re.S)[1]
    field.fill("")
    assert page.evaluate(guard + prepare) == 1
    cdp = context.new_cdp_session(page)
    cdp.send("Input.dispatchKeyEvent", {"type": "keyDown", "key": "c", "code": "KeyC", "windowsVirtualKeyCode": 67, "text": "c"})
    assert field.input_value() == "c"
    page.get_by_role("button", name="Back", exact=True).click()
    assert entry.is_visible()
    assert page.evaluate("window.__previewEvents.some(m => m.type === 'coi-focus' && !m.active)")
    entry.press("Enter")
    assert field.is_visible()
    assert not errors, errors
    assert not remote, remote
    browser.close()

print("COI offline search, all 250 records, result scrolling, and typing bridge passed")
