"""Playwright regression for the isolated desktop_web_test_server adapter only."""
import json
from pathlib import Path
from playwright.sync_api import sync_playwright, expect
from desktop_test_navigation import behavior_tab, open_page
from project_paths import PROJECT_ROOT

OUT = PROJECT_ROOT / 'output/playwright/preview-controls'
BRIDGE = """window.pywebview={api:{dispatch:async(command,payload={})=>{
 const r=await fetch('/rpc',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({command,payload})});
 return r.json();
}}};"""


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    checks, errors, calls = [], [], []
    with sync_playwright() as p:
        browser = p.chromium.launch(channel='msedge', headless=True)
        page = browser.new_page(viewport={'width':1360, 'height':900})
        page.add_init_script(BRIDGE)
        page.on('pageerror', lambda e: errors.append(str(e)))
        page.on('request', lambda r: calls.append(r.post_data_json['command']) if r.method == 'POST' and r.url.endswith('/rpc') else None)
        page.goto('http://127.0.0.1:8877')
        expect(page.locator('.profile-select option:checked')).to_have_text('交互验证')
        expect(page.locator('.scenario-preview [data-target]')).to_be_visible()
        behavior_tab(page, '画面感知')
        enemy = page.get_by_role('textbox',name='敌人标识颜色',exact=True)
        picker = page.get_by_label('敌人标识颜色色盘',exact=True)
        expect(picker).to_have_value('#ff00ff')
        enemy.fill('00ff00')
        expect(picker).to_have_value('#00ff00')
        enemy.fill('#oops')
        expect(enemy).to_have_attribute('aria-invalid','true')
        expect(enemy).to_have_value('#oops')
        picker.fill('#ff00ff')
        expect(enemy).to_have_value('#FF00FF')
        expect(enemy).to_have_attribute('aria-invalid','false')
        friend = page.get_by_label('友军标识颜色色盘',exact=True)
        friend.fill('#0080ff')
        expect(page.get_by_role('textbox',name='友军标识颜色',exact=True)).to_have_value('#0080FF')
        friend.fill('#00ffff')
        expect(page.locator('.save-state')).to_have_text('已保存')
        page.screenshot(path=str(OUT/'palette.png'))
        checks.append('Both color inputs synchronize with HEX; invalid draft is preserved and recoverable')
        behavior_tab(page, '目标规则')
        page.get_by_role('button',name='进入场景试算',exact=True).click()
        page.get_by_label('抓取阶段').select_option('follow')
        svg = page.locator('.scenario-stage-shell .observation-surface > svg')
        svg.evaluate("e=>Promise.all(document.getAnimations().filter(a=>a.effect.getTiming().iterations!==Infinity).map(a=>a.finished.catch(()=>{})))")
        target = svg.locator('[data-target]')
        def point(loc):
            return loc.evaluate('(e)=>[Number(e.getAttribute("cx")),Number(e.getAttribute("cy"))]')
        before = point(target)
        # Click open canvas to place the target, then grab the target itself.
        x,y=svg.evaluate('e=>{const p=new DOMPoint(-65,35).matrixTransform(e.getScreenCTM());return [p.x,p.y]}')
        page.mouse.click(x,y)
        page.wait_for_function("document.querySelector('.scenario-stage-shell [data-target]').getAttribute('cx') < 0")
        placed=point(target)
        assert abs(placed[0]+65)<2 and abs(placed[1]-35)<2,(before,placed)
        x,y=target.evaluate('e=>{const p=new DOMPoint(e.cx.baseVal.value,e.cy.baseVal.value).matrixTransform(e.getScreenCTM());return [p.x,p.y]}')
        scale=svg.evaluate('e=>1/e.getScreenCTM().a')
        page.mouse.move(x,y); page.mouse.down()
        assert point(target)==placed
        page.mouse.move(x+20,y+12,steps=4); page.mouse.up()
        after=point(target)
        assert abs(after[0]-placed[0]-20*scale)<.01 and abs(after[1]-placed[1]-12*scale)<.01,(placed,after,scale)
        page.mouse.move(x+50,y+50)
        assert point(target)==after
        svg.focus(); page.keyboard.press('ArrowLeft')
        assert abs(point(target)[0]-(after[0]-1))<.001
        expect(page.locator('.save-state')).to_have_text('已保存')
        checks.append('Click places the target; dragging it preserves the grab offset; release and keyboard work')
        page.wait_for_timeout(250)  # Existing geometry debounce + local bridge completion.
        count=calls.count('geometry')
        radii={stage:svg.locator(f'[data-range="{stage}"]').get_attribute('r') for stage in ['acquire','follow']}
        opener=page.get_by_role('button',name='1:1 实际大小',exact=True)
        dialog=page.get_by_role('dialog',name='识别与采集大小')
        observation=dialog.locator('.actual-size-surface > svg')

        def centered(width,height):
            bounds=dialog.bounding_box()
            plot=observation.bounding_box()
            assert abs(bounds['x']+bounds['width']/2-width/2)<1,bounds
            assert abs(bounds['y']+bounds['height']/2-height/2)<1,bounds
            assert abs(plot['x']+plot['width']/2-width/2)<1,plot
            assert dialog.evaluate('e=>e.scrollWidth<=e.clientWidth+1')
            return plot

        opener.click()
        expect(dialog).to_be_visible()
        expect(observation).to_have_attribute('viewBox','-320 -256 640 512')
        plot=centered(1360,900)
        assert (plot['width'],plot['height'])==(640,512),plot
        expect(dialog.get_by_role('button')).to_have_count(1)
        expect(dialog.locator('input, select, .observation-capture-frame')).to_have_count(0)
        expect(dialog.locator('.observation-dimensions dd')).to_have_text(
            ['640 × 512 px','未绑定模型',f'{float(radii["follow"]):.1f} px'])
        assert calls.count('geometry')==count, 'Opening the actual-size dialog must reuse geometry'

        actual_target=observation.locator('[data-target]')
        before=point(actual_target)
        page.mouse.move(plot['x']+20,plot['y']+20)
        page.mouse.down(); page.mouse.move(plot['x']+40,plot['y']+44,steps=3); page.mouse.up()
        assert point(actual_target)==before
        box=actual_target.bounding_box()
        x,y=box['x']+box['width']/2,box['y']+box['height']/2
        page.mouse.move(x,y); page.mouse.down(); page.mouse.move(x+18,y+9,steps=3); page.mouse.up()
        assert point(actual_target)==[before[0]+18,before[1]+9]
        after=point(actual_target)
        page.set_viewport_size({'width':824,'height':500})
        expect(dialog.get_by_text('显示比例',exact=False)).to_be_visible()
        plot=centered(824,500)
        assert plot['width']<640 and abs(plot['width']/plot['height']-1.25)<.002,plot
        page.keyboard.press('Escape')
        expect(opener).to_be_focused()
        assert point(target)==after
        expect(page.locator('.save-state')).to_have_text('已保存')
        checks.append('Centered actual-size dialog shows the full capture at 1:1 and allows only target drag')
        checks.append('Short viewport keeps an equal scale and discloses fit; Escape returns focus and target state')

        page.set_viewport_size({'width':1360,'height':900})
        frame=svg.locator('.observation-capture-frame')
        original_width=frame.bounding_box()['width']
        original_scale=svg.evaluate('e=>e.getScreenCTM().a')
        open_page(page, '行为设置')
        behavior_tab(page, '画面感知')
        page.get_by_role('button',name='选择模型…',exact=True).click()
        page.get_by_role('dialog',name='使用识别模型').get_by_role('button',name='载入模型设置',exact=True).click()
        page.get_by_role('spinbutton',name='捕获宽度',exact=True).fill('480')
        page.get_by_role('spinbutton',name='捕获高度',exact=True).fill('384')
        open_page(page,'场景试算')
        expect(frame).to_have_attribute('width','480')
        expect(frame).to_have_attribute('height','384')
        assert abs(frame.bounding_box()['width']/original_width-.75)<.001
        assert abs(svg.evaluate('e=>e.getScreenCTM().a')-original_scale)<.001
        opener.click()
        expect(dialog.locator('.observation-dimensions dd').nth(0)).to_have_text('480 × 384 px')
        expect(dialog.locator('.observation-dimensions dd').nth(1)).to_have_text('480 × 384 px')
        plot=centered(1360,900)
        assert (plot['width'],plot['height'])==(480,384),plot
        dialog.screenshot(path=str(OUT/'actual-size-480x384.png'))
        page.keyboard.press('Escape')
        expect(opener).to_be_focused()
        open_page(page,'行为设置')
        behavior_tab(page,'画面感知')
        page.get_by_role('spinbutton',name='捕获宽度',exact=True).fill('960')
        page.get_by_role('spinbutton',name='捕获高度',exact=True).fill('540')
        open_page(page,'场景试算')
        opener.click()
        expect(observation).to_have_attribute('viewBox','-480 -270 960 540')
        expect(dialog.locator('.observation-dimensions dd').nth(0)).to_have_text('960 × 540 px')
        expect(dialog.locator('.observation-dimensions dd').nth(1)).to_have_text('480 × 384 px')
        checks.append('Smaller capture changes only its frame on the scenario page; the dialog distinguishes model and capture size')
        high_dpi=browser.new_page(viewport={'width':1000,'height':740},device_scale_factor=1.25)
        high_dpi.add_init_script(BRIDGE)
        high_dpi.goto('http://127.0.0.1:8877')
        open_page(high_dpi,'场景试算')
        high_dpi.get_by_role('button',name='1:1 实际大小',exact=True).click()
        bounds=high_dpi.locator('.actual-size-surface > svg').bounding_box()
        assert abs(bounds['width']*1.25-640)<.1 and abs(bounds['height']*1.25-512)<.1,bounds
        checks.append('At 125 percent display scaling the preview still occupies exactly 640 by 512 device pixels')
        assert not errors,errors
        result={'checks':checks,'page_errors':errors,'geometry_calls':calls.count('geometry')}
        (OUT/'results.json').write_text(json.dumps(result,ensure_ascii=False,indent=2),encoding='utf-8')
        print(json.dumps(result,ensure_ascii=False))
        browser.close()


if __name__=='__main__': main()
