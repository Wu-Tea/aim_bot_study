"""Human diagram and material checks against the temporary desktop web adapter.

Run after desktop_web_test_server.py. Never uses a live runtime or user profiles.
The native geometry response is the reference, not a duplicated geometry formula.
"""
import json
from playwright.sync_api import sync_playwright, expect
from desktop_test_navigation import PRIMARY_PAGES, behavior_tab, open_page
from project_paths import PROJECT_ROOT

OUT = PROJECT_ROOT / 'output/playwright/solid-glass'
BRIDGE = """window.pywebview={api:{dispatch:async(command,payload={})=>{
 const response=await fetch('/rpc',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({command,payload})});
 const result=await response.json();
 if(command==='geometry' && result.ok)window.lastGeometry={request:payload,response:result.data};
 return result;
}}};"""


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    errors, checks, cases = [], [], []
    with sync_playwright() as p:
        browser = p.chromium.launch(channel='msedge', headless=True)
        page = browser.new_page(viewport={'width':1360, 'height':900})
        page.add_init_script(BRIDGE)
        page.on('pageerror', lambda e: errors.append(str(e)))
        page.goto('http://127.0.0.1:8877')
        expect(page.locator('.scenario-preview [data-target]')).to_be_visible()
        page.locator('.profile-select').select_option(label='交互验证')
        expect(page.locator('.target-silhouette')).to_have_attribute('data-pose', 'standing')
        page.screenshot(path=str(OUT/'workspace.png'))
        page.get_by_role('button',name='进入场景试算').click()
        page.get_by_role('button',name='算法逻辑').click()
        height = page.get_by_role('slider', name='目标高度', exact=False)
        for mode in ('acquire', 'follow'):
            page.get_by_label('抓取阶段').select_option(mode)
            for posture in ('standing','crouching','wide'):
                page.locator(f'.hud-poses button[data-pose="{posture}"]').click()
                for size in (1,22,90):
                    height.fill(str(size))
                    page.wait_for_function("([pose,height,mode])=>window.lastGeometry?.request.pose===pose && window.lastGeometry.request.height===height && window.lastGeometry.request.mode===mode", arg=[posture,size,mode])
                    expect(page.locator('.target-silhouette')).to_have_attribute('data-pose',posture)
                    # Wait for React to commit the response; use the independent
                    # native aim position to inspect the diagram's coordinate map.
                    page.wait_for_function("()=>{const g=lastGeometry.response,b=document.querySelector('[data-body]');return Math.abs(b.transform.baseVal.consolidate().matrix.f+g.aim[1])<.001}")
                    result = page.locator('.observation-surface > svg').evaluate("""svg=>{
                      const g=lastGeometry.response,body=svg.querySelector('[data-body]'),target=svg.querySelector('[data-target]');
                      const relative=svg.getCTM().inverse().multiply(body.getCTM());
                      const aim=new DOMPoint(...g.aim).matrixTransform(relative);
                      const region=svg.querySelector('[data-target-region]');
                      const picture=svg.querySelector('[data-pose-image]');
                      const imageScale=picture.querySelector('image').getCTM();
                      return {aim:[aim.x,aim.y],target:['cx','cy'].map(k=>Number(target.getAttribute(k))),
                        dimensions:['width','height'].map(k=>Number(picture.getAttribute(k))),expectedDimensions:[g.body_width,g.body_height],
                        uniformScale:Math.abs(imageScale.a-imageScale.d)<.000001,
                        region:['x','y','width','height'].map(k=>Number(region.getAttribute(k))),
                        expectedRegion:[g.region[0],g.region[1],g.region[2]-g.region[0],g.region[3]-g.region[1]],
                        radius:[...svg.querySelectorAll('[data-range]')].map(e=>Number(e.getAttribute('r'))),
                        expectedRadius:[g.radius,g.follow_radius]};
                    }""")
                    for actual, expected in [('aim','target'),('dimensions','expectedDimensions'),('region','expectedRegion'),('radius','expectedRadius')]:
                        assert all(abs(a-b)<.001 for a,b in zip(result[actual],result[expected])),result
                    assert result['uniformScale'],result
                    cases.append(dict(mode=mode,pose=posture,height=size))
        checks.append('18 pose/height/stage cases preserve native aim, body dimensions, region and radii')
        page.get_by_role('button',name='编辑跟枪抓取参数').click()
        behavior_tab(page, '目标规则')
        page.get_by_role('button',name='进入场景试算',exact=True).click()
        for posture in ('standing','crouching','wide'):
            page.get_by_role('slider',name='目标高度',exact=False).fill('22')
            page.locator(f'.hud-poses button[data-pose="{posture}"]').click()
            expect(page.locator('.scenario-stage-shell .target-silhouette')).to_have_attribute('data-pose',posture)
            page.get_by_role('button',name='1:1 实际大小',exact=True).click()
            dialog=page.get_by_role('dialog',name='识别与采集大小')
            expect(dialog.locator('.target-silhouette')).to_have_attribute('data-pose',posture)
            identifiers=page.locator('svg [id]').evaluate_all('(es)=>es.map(e=>e.id)')
            assert len(identifiers)==len(set(identifiers)),identifiers
            dialog.screenshot(path=str(OUT/(posture+'.png')))
            page.keyboard.press('Escape')
            expect(page.locator('.scenario-stage-shell .target-silhouette')).to_have_attribute('data-pose',posture)
        checks.append('Expanded diagrams have unique SVG definitions and preserve the pose on return')
        svg=page.locator('.scenario-stage-shell .observation-surface > svg')
        svg.focus()
        start=svg.locator('[data-target]').evaluate('(e)=>Number(e.getAttribute("cx"))')
        page.keyboard.press('Shift+ArrowRight')
        expect(svg.locator('[data-target]')).to_have_attribute('cx',str(int(start+10)))
        box=svg.bounding_box()
        client=page.context.new_cdp_session(page)
        page.get_by_role('button',name='关闭算法面板').click()
        target_box=svg.locator('[data-target]').bounding_box()
        touch={'x':target_box['x']+target_box['width']/2,'y':target_box['y']+target_box['height']/2,'id':1}
        client.send('Input.dispatchTouchEvent',{'type':'touchStart','touchPoints':[touch]})
        client.send('Input.dispatchTouchEvent',{'type':'touchMove','touchPoints':[{**touch,'x':touch['x']+20}]})
        client.send('Input.dispatchTouchEvent',{'type':'touchCancel','touchPoints':[]})
        after=svg.locator('[data-target]').evaluate('(e)=>Number(e.getAttribute("cx"))')
        assert after>start+10,(start,after)
        expect(svg).not_to_have_attribute('data-dragging','true')
        checks.append('Shift+arrow moves 10 capture pixels; Chromium touch drag and cancellation release correctly')
        contrast=page.evaluate("""()=>{
          const ctx=document.createElement('canvas').getContext('2d',{willReadFrequently:true});
          const probe=document.createElement('span');
          document.body.append(probe);
          const luminance=token=>{
            probe.style.color='var(--bg)';
            ctx.fillStyle=getComputedStyle(probe).color;
            ctx.fillRect(0,0,1,1);
            probe.style.color=`var(${token})`;
            ctx.fillStyle=getComputedStyle(probe).color;
            ctx.fillRect(0,0,1,1);
            const [r,g,b]=Array.from(ctx.getImageData(0,0,1,1).data).slice(0,3)
              .map(c=>c/255).map(c=>c<=.04045?c/12.92:((c+.055)/1.055)**2.4);
            return r*.2126+g*.7152+b*.0722;
          };
          const results=['--ink','--muted'].flatMap(fg=>['--bg','--paper','--floating','--selected'].map(bg=>{
            const a=luminance(fg),b=luminance(bg);
            return {fg,bg,ratio:(Math.max(a,b)+.05)/(Math.min(a,b)+.05)};
          }));
          probe.remove();
          return results;
        }""")
        assert all(row['ratio']>=4.5 for row in contrast),contrast
        assert page.locator('.runtime-fps strong').evaluate_all('(items)=>items.every(e=>getComputedStyle(e).filter==="none")')
        checks.append('Eight core text/surface contrast pairs exceed 4.5:1; FPS text has no foreground filter')
        for width,tall in [(1360,900),(824,600)]:
            page.set_viewport_size({'width':width,'height':tall})
            for index,name in enumerate(PRIMARY_PAGES):
                open_page(page, name)
                expect(page.get_by_role('heading',name=name,exact=True)).to_be_visible()
                assert page.evaluate('document.documentElement.scrollWidth<=innerWidth')
                assert page.locator('.window-controls').evaluate('(e)=>e.getBoundingClientRect().right<=innerWidth')
                page.screenshot(path=str(OUT/f'page-{index}-{width}.png'))
        page.emulate_media(reduced_motion='reduce')
        assert page.evaluate("matchMedia('(prefers-reduced-motion: reduce)').matches")
        checks.append('Primary pages fit at 1360×900 and the 824×600 desktop minimum')
        assert not errors,errors
        result=dict(checks=checks,cases=cases,contrast=contrast,page_errors=errors)
        (OUT/'results.json').write_text(json.dumps(result,ensure_ascii=False,indent=2),encoding='utf-8')
        print(json.dumps(result,ensure_ascii=False))
        browser.close()


if __name__=='__main__': main()
