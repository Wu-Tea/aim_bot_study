"""Exercise shared preview scenarios using temporary profiles and no actuators."""
import json
from playwright.sync_api import sync_playwright,expect
from desktop_test_navigation import behavior_tab, open_page
from project_paths import PROJECT_ROOT

OUT=PROJECT_ROOT/'output/playwright/integrated-preview'
BRIDGE="""window.calls=[];window.pywebview={api:{dispatch:async(command,payload={})=>{
 window.calls.push({command,payload});const r=await fetch('/rpc',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({command,payload})});
 const result=await r.json();if(command==='geometry'&&result.ok)window.lastGeometry={request:payload,response:result.data};return result;}}};"""

def main():
    OUT.mkdir(parents=True,exist_ok=True)
    errors=[]
    with sync_playwright() as p:
        browser=p.chromium.launch(channel='msedge',headless=True)
        page=browser.new_page(viewport={'width':1360,'height':940});page.add_init_script(BRIDGE)
        page.on('pageerror',lambda e:errors.append(str(e)))
        page.goto('http://127.0.0.1:8877')
        expect(page.locator('.target-silhouette')).to_be_visible()
        initial_requests = page.evaluate('calls.filter(c => c.command === "geometry").length')
        behavior_tab(page, '控制响应')
        behavior_tab(page, '目标规则')
        expect(page.locator('.target-silhouette')).to_be_visible()
        page.wait_for_timeout(150)
        assert page.evaluate('calls.filter(c => c.command === "geometry").length') == initial_requests
        expect(page.get_by_role('button',name='打开姿态演示')).to_have_count(0)
        compact=page.locator('.scenario-preview')
        aside=page.locator('.algorithm-workspace')
        def settled():
            expect(aside.locator('.scenario-state')).not_to_have_text('正在更新计算…')
            page.wait_for_timeout(150)
        def loaded(scope):
            scope.locator('image').evaluate('async e=>{const image=new Image();image.src=e.href.baseVal;await image.decode();if(!image.naturalWidth)throw Error("missing image");}')
        page.screenshot(path=str(OUT/'workspace.png'))
        expect(compact.get_by_role('button')).to_have_count(1)
        expect(compact.get_by_role('combobox')).to_have_count(0)
        expect(compact.get_by_role('img')).not_to_have_attribute('tabindex', '0')
        expect(compact.locator('[data-range]')).to_have_count(1)
        demo=compact.get_by_role('img').bounding_box()
        initial_x=compact.locator('[data-target]').get_attribute('cx')
        page.mouse.move(demo['x']+20,demo['y']+20)
        page.mouse.down();page.mouse.move(demo['x']+60,demo['y']+30);page.mouse.up()
        expect(compact.locator('[data-target]')).to_have_attribute('cx',initial_x)
        compact.get_by_role('button',name='查看详情').click()
        expect(aside).to_be_visible()
        aside.get_by_label('观察阶段').select_option('follow')
        page.get_by_role('button',name='返回行为设置',exact=True).click()
        expect(compact.locator('h2')).to_have_text('跟枪抓取范围')
        compact.get_by_role('button',name='查看详情').click()
        aside.get_by_label('观察阶段').select_option('acquire')
        for pose in ['standing','crouching','wide','run_left','run_right']:
            aside.get_by_label('姿态',exact=True).select_option(pose)
            expect(aside.locator('[data-pose-image]')).to_have_attribute('data-pose-image',pose)
            loaded(aside)
            bounds=aside.locator('[data-pose-image]').evaluate('e=>{const m=e.querySelector("image").getScreenCTM();return [m.a,m.d];}')
            assert abs(bounds[0]-bounds[1])<1e-6,bounds
        aside.get_by_role('slider',name='目标高度',exact=False).fill('1')
        aside.get_by_label('姿态',exact=True).select_option('wide')
        aside.get_by_role('spinbutton',name='水平偏差',exact=False).fill('174.75')
        settled()
        size=aside.locator('.observation-surface').bounding_box()['width']
        assert size>=200,size
        page.screenshot(path=str(OUT/'small-overview.png'))
        aside.get_by_label('预览视图').select_option('detail')
        assert aside.locator('[data-pose-image]').bounding_box()['width']>150
        page.screenshot(path=str(OUT/'small-detail.png'))
        aside.get_by_role('slider',name='目标高度',exact=False).fill('40')
        aside.get_by_label('姿态',exact=True).select_option('run_left')
        aside.get_by_label('预览视图').select_option('overview')
        aside.get_by_role('button',name='复位目标').click();settled()
        before=page.evaluate('calls.filter(c=>c.command==="geometry").length')
        aside.get_by_role('button',name='播放移动',exact=True).click()
        page.wait_for_function('lastGeometry.response.samples?.length===161')
        page.wait_for_timeout(150)
        x0=float(aside.locator('[data-target]').get_attribute('cx'))
        response0=aside.locator('[data-response-axis="0"]').inner_text()
        cdp=page.context.new_cdp_session(page);cdp.send('Performance.enable')
        def metrics(): return {m['name']:m['value'] for m in cdp.send('Performance.getMetrics')['metrics']}
        start_metrics=metrics()
        page.wait_for_timeout(700)
        end_metrics=metrics()
        motion_ms={name:round((end_metrics[name]-start_metrics[name])*1000,3) for name in ['ScriptDuration','LayoutDuration','TaskDuration']}
        x1=float(aside.locator('[data-target]').get_attribute('cx'))
        assert x1<x0,(x0,x1)
        assert response0!=aside.locator('[data-response-axis="0"]').inner_text()
        assert page.evaluate('calls.filter(c=>c.command==="geometry").length')==before+1
        aside.get_by_role('button',name='暂停移动',exact=True).click();settled()
        x_before_feedback = aside.locator('[data-target]').get_attribute('cx')
        expect(page.locator('.runtime-fps strong')).to_have_count(3)
        open_page(page, '运行反馈')
        expect(page.get_by_role('heading',name='运行反馈',exact=True)).to_be_visible()
        open_page(page, '场景试算')
        expect(aside.get_by_label('姿态',exact=True)).to_have_value('run_left')
        expect(aside.locator('[data-target]')).to_have_attribute('cx',x_before_feedback)
        page.screenshot(path=str(OUT/'running-main.png'))
        aside.get_by_label('预览视图').select_option('detail')
        page.screenshot(path=str(OUT/'running-main-detail.png'))
        page.get_by_role('button',name='编辑首次瞄准参数').click()
        expect(page.locator('[id="f-gamepad.ads.output_limit_x"]')).to_be_focused()
        behavior_tab(page, '目标规则')
        expect(compact.locator('[data-pose-image]')).to_have_attribute('data-pose-image','run_left')
        shown_x=compact.locator('[data-target]').get_attribute('cx')
        compact.get_by_role('button',name='查看详情').click()
        aside.get_by_role('button',name='打开观察窗口').click()
        dialog=page.get_by_role('dialog',name='范围观察')
        expect(dialog.get_by_label('姿态',exact=True)).to_have_value('run_left')
        expect(dialog.locator('[data-target]')).to_have_attribute('cx',shown_x)
        dialog.get_by_label('预览视图').select_option('detail')
        dialog.locator('.reference-settings summary').click()
        dialog.get_by_label('显示并调整参考点').check()
        joint=dialog.get_by_role('button',name='调整头部参考点')
        original=joint.get_attribute('cx');target=dialog.locator('[data-target]').get_attribute('cx')
        joint.focus();page.keyboard.press('ArrowRight')
        assert joint.get_attribute('cx')!=original
        assert dialog.locator('[data-target]').get_attribute('cx')==target
        dialog.get_by_text('参考点数据',exact=True).click()
        expect(dialog.get_by_label('演示参考点 JSON')).to_be_visible()
        data=json.loads(dialog.get_by_label('演示参考点 JSON').input_value())
        assert data['source']=='manual-demo-points' and len(data['points'])==17
        dialog.get_by_role('button',name='恢复参考点').click()
        expect(joint).to_have_attribute('cx',original)
        dialog.screenshot(path=str(OUT/'running-detail.png'))
        dialog.get_by_label('观察阶段').select_option('follow')
        dialog.get_by_label('姿态',exact=True).select_option('run_right')
        dialog.get_by_role('button',name='播放移动',exact=True).click()
        page.wait_for_function('lastGeometry.request.pose==="run_right"&&lastGeometry.request.motion')
        page.wait_for_timeout(200)
        page.keyboard.press('Escape')
        expect(dialog).to_have_count(0)
        expect(aside.get_by_role('button',name='打开观察窗口')).to_be_focused()
        settled()
        x=aside.locator('[data-target]').get_attribute('cx')
        page.get_by_role('button',name='返回行为设置',exact=True).click()
        expect(compact.locator('h2')).to_have_text('跟枪抓取范围')
        expect(compact.locator('[data-pose-image]')).to_have_attribute('data-pose-image','run_right')
        expect(compact.locator('[data-target]')).to_have_attribute('cx',x)
        expect(page.locator('.save-state')).to_have_text('已保存')
        assert not page.evaluate('calls.some(c=>["save","start","reload","stop"].includes(c.command))')
        # Current tuning values are used by the same scene, even after playback.
        behavior_tab(page, '控制响应')
        field=page.locator('[id="f-gamepad.bodylock.output_limit_x"]')
        field.fill('20')
        behavior_tab(page, '目标规则')
        page.wait_for_function('lastGeometry.request.values["gamepad.bodylock.output_limit_x"]===.2')
        assert page.evaluate('lastGeometry.request.values["gamepad.bodylock.output_limit_x"]')==.2
        assert abs(page.evaluate('lastGeometry.response.stick[0]'))<=.20001
        compact.get_by_role('button',name='查看详情').click()
        expect(aside.get_by_label('姿态',exact=True)).to_have_value('run_right')
        expect(aside.get_by_label('观察阶段')).to_have_value('follow')
        expect(aside.get_by_label('当前规则判断')).to_be_visible()
        aside.get_by_role('button',name='播放移动',exact=True).click()
        page.wait_for_function('lastGeometry.request.motion===true')
        page.get_by_role('button',name='编辑持续跟随参数').click()
        behavior_tab(page, '目标规则')
        page.wait_for_function('lastGeometry.request.motion===false')
        compact.get_by_role('button',name='查看详情').click()
        expect(aside.get_by_role('button',name='播放移动',exact=True)).to_be_visible()
        aside.get_by_role('button',name='播放移动',exact=True).click()
        page.wait_for_function('lastGeometry.request.motion===true')
        open_page(page, '行为设置');behavior_tab(page, '动作联动')
        page.wait_for_timeout(200)
        calls=page.evaluate('calls.filter(c=>c.command==="geometry").length')
        page.wait_for_timeout(300)
        assert page.evaluate('calls.filter(c=>c.command==="geometry").length')==calls
        open_page(page, '场景试算')
        expect(aside.get_by_role('button',name='播放移动',exact=True)).to_be_visible()
        layouts=[]
        for width,height in [(1360,940),(824,600)]:
            page.set_viewport_size({'width':width,'height':height})
            aside.get_by_role('button',name='打开观察窗口').click()
            dialog=page.get_by_role('dialog',name='范围观察')
            box=dialog.bounding_box()
            assert box['x']>=0 and box['y']>=0 and box['x']+box['width']<=width+1 and box['y']+box['height']<=height+1,box
            assert dialog.evaluate('e=>e.scrollWidth<=e.clientWidth+1')
            dialog.screenshot(path=str(OUT/f'dialog-{width}.png'))
            layouts.append(dict(width=width,height=height,dialog=box))
            page.keyboard.press('Escape')
        assert not errors,errors
        result=dict(shared_poses=5,compact_detail_state_shared=True,edit_parameters_stops=True,small_target_zoom=True,native_samples=161,motion_geometry_calls=1,
                    parameter_response=True,reference_editing=True,close_stops=True,hidden_stops=True,motion_700ms=motion_ms,layouts=layouts,page_errors=errors)
        (OUT/'results.json').write_text(json.dumps(result,ensure_ascii=False,indent=2),encoding='utf-8')
        print(json.dumps(result,ensure_ascii=False))
        browser.close()

if __name__=='__main__':main()
