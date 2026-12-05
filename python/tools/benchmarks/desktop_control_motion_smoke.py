"""Control geometry and interruptible state feedback; temporary web adapter only."""
import json
from playwright.sync_api import sync_playwright,expect
from project_paths import PROJECT_ROOT

OUT=PROJECT_ROOT/'output/playwright/control-motion'
BRIDGE="""window.calls=[];window.pywebview={api:{dispatch:async(command,payload={})=>{
 calls.push({command,payload});if(command==='window_resize')return {ok:true,data:true};
 const r=await fetch('/rpc',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({command,payload})});return r.json();}}};"""

def main():
    OUT.mkdir(parents=True,exist_ok=True)
    errors=[]
    with sync_playwright() as p:
        browser=p.chromium.launch(channel='msedge',headless=True)
        page=browser.new_page(viewport={'width':1360,'height':940});page.add_init_script(BRIDGE)
        page.on('pageerror',lambda e:errors.append(str(e)))
        page.goto('http://127.0.0.1:8877')
        expect(page.locator('.save-state')).to_have_text('已保存')
        page.get_by_role('button',name='画面感知',exact=True).click()
        switch=page.locator('.switch').first
        geometry=switch.evaluate('''e=>{const r=e.getBoundingClientRect(),s=getComputedStyle(e),k=getComputedStyle(e,'::before');return {width:r.width,height:r.height,left:parseFloat(k.left),top:parseFloat(k.top),knob:parseFloat(k.width),border:parseFloat(s.borderLeftWidth)};}''')
        assert geometry['left'] == geometry['top'] and geometry['knob'] > 0, geometry
        assert geometry['height'] == geometry['knob'] + 2 * (geometry['top'] + geometry['border']), geometry
        assert geometry['width'] - geometry['height'] == 16, geometry
        def tx():return switch.evaluate("e=>new DOMMatrix(getComputedStyle(e,'::before').transform).m41")
        switch.uncheck();page.wait_for_timeout(220)
        assert tx()==0
        movement=switch.evaluate('''async e=>{e.click();await new Promise(r=>setTimeout(r,50));return new DOMMatrix(getComputedStyle(e,'::before').transform).m41;}''')
        assert 0<movement<16,movement
        page.wait_for_timeout(200);assert tx()==16
        # Rapid reversal must settle at the logical state without queued motion.
        switch.evaluate('''async e=>{e.click();await new Promise(r=>setTimeout(r,45));e.click();}''')
        page.wait_for_timeout(220);expect(switch).to_be_checked();assert tx()==16
        switch.focus();page.keyboard.press('Space');page.wait_for_timeout(220)
        expect(switch).not_to_be_checked();assert tx()==0
        switch.evaluate('e=>e.disabled=true');switch.evaluate('e=>e.click()')
        expect(switch).not_to_be_checked();switch.evaluate('e=>e.disabled=false')
        page.emulate_media(reduced_motion='reduce')
        switch.check()
        assert tx()==16 and switch.evaluate("e=>getComputedStyle(e,'::before').transitionDuration")=='0s'
        page.emulate_media(reduced_motion='no-preference')
        # The 6px edge remains a native resize hit area, not an empty painted inset.
        for edge,x,y in [('n',680,2),('s',680,938),('w',2,470),('e',1358,470),('nw',2,2),('ne',1358,2),('sw',2,938),('se',1358,938)]:
            assert page.evaluate('([x,y])=>document.elementFromPoint(x,y).dataset.edge',[x,y])==edge
            page.mouse.click(x,y)
            assert page.evaluate('calls.at(-1)')==dict(command='window_resize',payload={'edge':edge})
        page.evaluate('dispatchEvent(new CustomEvent("desktop-window-state",{detail:{maximized:true}}))')
        expect(page.locator('.window-resize-grips')).to_have_count(0)
        page.evaluate('dispatchEvent(new CustomEvent("desktop-window-state",{detail:{maximized:false}}))')
        expect(page.locator('.window-resize-grips')).to_have_count(1)
        page.locator('.window-close').hover();page.wait_for_timeout(160)
        page.screenshot(path=str(OUT/'controls.png'))
        page.screenshot(path=str(OUT/'caption-hover.png'),clip={'x':1192,'y':0,'width':168,'height':72})
        row=switch.locator('xpath=..');row.screenshot(path=str(OUT/'switch-on.png'))
        switch.uncheck();page.wait_for_timeout(220);row.screenshot(path=str(OUT/'switch-off.png'))
        assert not errors,errors
        result=dict(geometry=geometry,intermediate_translation=movement,rapid_reversal=True,keyboard=True,disabled=True,reduced_motion=True,resize_edges=8,maximized_hides_grips=True,page_errors=errors)
        (OUT/'results.json').write_text(json.dumps(result,indent=2),encoding='utf-8')
        print(json.dumps(result))
        browser.close()

if __name__=='__main__':main()
