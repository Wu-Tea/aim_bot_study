"""Check a long curve list against the isolated desktop web adapter."""
from playwright.sync_api import expect, sync_playwright

from desktop_test_navigation import open_page
from desktop_web_preview_smoke import BRIDGE


def check(browser, preference):
    page = browser.new_page(viewport={"width": 824, "height": 600}, reduced_motion=preference)
    page.add_init_script(BRIDGE)
    page.goto("http://127.0.0.1:8877")
    expect(page.locator(".save-state")).to_have_text("已保存")
    page.evaluate("""() => {
        const dispatch = window.pywebview.api.dispatch;
        window.pywebview.api.dispatch = async (...args) => {
            const result = await dispatch(...args);
            if (args[0] === 'curve_library' && result.ok) {
                const entry = result.data.entries.find(e => e.readonly && e.points.length > 2);
                for (let i=0; i<26; i++) result.data.entries.push({...entry, id:'motion-'+i, name:'测试曲线 '+i});
            }
            return result;
        };
        window.moves = [];
        const animate = Element.prototype.animate;
        Element.prototype.animate = function(...args) {
            const motion = animate.apply(this, args);
            if (this.matches('.curve-transition path')) {
                motion.pause();
                window.moves.push(motion);
            }
            return motion;
        };
    }""")
    open_page(page, "曲线库")
    entry = page.get_by_role("button", name="测试曲线 23", exact=True)
    entry.scroll_into_view_if_needed()
    fieldset = page.locator(".workspace-fields")
    scroll = fieldset.evaluate("el => el.scrollTop")
    thumb = entry.locator("svg").bounding_box()
    entry.focus()
    entry.press("Enter")
    back = page.get_by_role("button", name="返回曲线库", exact=True)
    expect(back).to_be_focused()
    active = preference == "no-preference"
    assert page.evaluate("moves.length") == int(active)
    if active:
        # The first frame maps the SVG center exactly onto the clicked thumbnail.
        x,y = page.evaluate("""() => {
            moves[0].currentTime = 0;
            const m = moves[0].effect.target.getScreenCTM();
            const p = new DOMPoint(330,205).matrixTransform(m);
            return [p.x,p.y];
        }""")
        assert abs(x-thumb["x"]-thumb["width"]/2)<1 and abs(y-thumb["y"]-thumb["height"]/2)<1
        first, middle, last = page.evaluate("""() => {
            const animation = moves[0];
            return [1/3, 1/2, 2/3].map(fraction => {
                animation.currentTime = animation.effect.getTiming().duration * fraction;
                return animation.effect.getComputedTiming().progress;
            });
        }""")
        assert 0 < first < .1 and first < middle < .4 and .75 < last < 1, (first, middle, last)
        page.evaluate("moves[0].currentTime=80; moves[0].play()")
    back.press("Enter")
    expect(entry).to_be_focused()
    assert abs(fieldset.evaluate("el => el.scrollTop")-scroll)<2
    if active:
        assert page.evaluate("moves.length===2 && moves[0].playState==='idle'")
        page.evaluate("moves[1].finish()")
    expect(page.locator(".curve-transition")).to_be_hidden()

    entry.click()
    selector = page.get_by_label("选择控制点", exact=True)
    selector.select_option("2")
    field = page.get_by_label("控制点响应 %", exact=True)
    field.fill("32")
    back.click()
    expect(entry).to_be_focused()
    entry.click()
    expect(selector).to_have_value("2")
    expect(field).to_have_value("32")
    expect(page.get_by_role("button",name="保存为副本",exact=True)).to_be_disabled()
    open_page(page,"配置曲线")
    expect(page.locator(".curve-transition")).to_be_hidden()
    page.close()


if __name__ == "__main__":
    with sync_playwright() as p:
        browser = p.chromium.launch(channel="msedge", headless=True)
        for mode in ("no-preference","reduce"):
            check(browser, mode)
        browser.close()
    print("PASS anchored curve navigation, interrupted return, scroll, keyboard focus, pending text and reduced motion")
