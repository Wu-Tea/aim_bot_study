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
        created=page.request.post('http://127.0.0.1:8877/rpc',data={
            'command':'create','payload':{'name':'试算配置切换'}}).json()
        assert created['ok'],created
        page.goto('http://127.0.0.1:8877')
        expect(page.locator('.target-silhouette')).to_be_visible()
        modes = page.get_by_role('combobox', name='启动模式').locator('option')
        expect(modes).to_have_text(['AI 瞄准辅助', '仅手柄转译'])
        assert modes.evaluate_all('items => items.map(item => item.value)') == ['vision', 'gamepad']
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
        plot=compact.locator('.preview-surface > svg')
        expect(plot).to_have_attribute('tabindex', '0')
        expect(compact.locator('[data-range]')).to_have_count(1)
        target=compact.locator('[data-target]')
        initial_x=target.get_attribute('cx')
        box=target.bounding_box()
        x,y=box['x']+box['width']/2,box['y']+box['height']/2
        page.mouse.move(x,y)
        page.mouse.down();page.mouse.move(x-18,y+12,steps=15);page.mouse.up()
        expect(target).not_to_have_attribute('cx',initial_x)
        page.wait_for_function("lastGeometry.request.offset.every((v,i)=>v===Number(document.querySelector('.scenario-preview [data-target]').getAttribute(i?'cy':'cx')))")
        for axis in (0,1):
            expected=page.evaluate("i=>(lastGeometry.response.stick[i]*100).toFixed(1)+'%'",axis)
            expect(compact.locator(f'[data-response-axis="{axis}"]')).to_have_text(expected)
        # Crossing the ring stops both applied axes while the target remains draggable.
        page.mouse.move(x-18,y+12);page.mouse.down()
        page.mouse.move(x+200,y+12,steps=12)
        for axis in (0,1):
            expect(compact.locator(f'[data-response-axis="{axis}"]')).to_have_text('0.0%')
        page.mouse.move(x-18,y+12,steps=12);page.mouse.up()
        plot.focus();page.keyboard.press('ArrowRight')
        final_x=target.get_attribute('cx')
        compact.get_by_role('button',name='查看详情').click()
        expect(aside).to_be_visible()
        crosshair=aside.locator('[data-crosshair]')
        expect(aside.locator('[data-target]')).to_have_attribute('cx',final_x)
        aside.get_by_label('抓取阶段').select_option('follow')
        page.get_by_role('button',name='返回行为设置',exact=True).click()
        expect(compact.locator('h2')).to_have_text('跟枪抓取范围')
        compact.get_by_role('button',name='查看详情').click()
        aside.get_by_label('抓取阶段').select_option('acquire')
        for pose in ['standing','crouching','wide','run_left','run_right']:
            aside.locator(f'.scene-poses input[value="{pose}"]').check()
            expect(aside.locator('[data-pose-image]')).to_have_attribute('data-pose-image',pose)
            loaded(aside)
            bounds=aside.locator('[data-pose-image]').evaluate('e=>{const m=e.querySelector("image").getScreenCTM();return [m.a,m.d];}')
            assert abs(bounds[0]-bounds[1])<1e-6,bounds
        aside.get_by_role('slider',name='目标高度',exact=False).fill('1')
        aside.locator('.scene-poses input[value="wide"]').check()
        aside.get_by_role('spinbutton',name='水平偏差',exact=False).fill('174.75')
        settled()
        size=aside.locator('.observation-surface').bounding_box()['width']
        assert size>=200,size
        page.screenshot(path=str(OUT/'small-overview.png'))
        aside.get_by_label('预览视图').select_option('detail')
        assert aside.locator('[data-pose-image]').bounding_box()['width']>150
        page.screenshot(path=str(OUT/'small-detail.png'))
        aside.get_by_role('slider',name='目标高度',exact=False).fill('40')
        aside.locator('.scene-poses input[value="run_left"]').check()
        aside.get_by_label('预览视图').select_option('overview')
        aside.get_by_role('button',name='复位目标').click();settled()
        before=page.evaluate('calls.filter(c=>c.command==="geometry").length')
        aside.get_by_role('button',name='目标巡航',exact=True).click()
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
        aside.get_by_role('button',name='暂停巡航',exact=True).click();settled()
        x_before_feedback = aside.locator('[data-target]').get_attribute('cx')
        expect(page.locator('.runtime-fps strong')).to_have_count(3)
        open_page(page, '运行反馈')
        expect(page.get_by_role('heading',name='运行反馈',exact=True)).to_be_visible()
        open_page(page, '场景试算')
        expect(aside.locator('.scene-poses input[value="run_left"]')).to_be_checked()
        expect(aside.locator('[data-target]')).to_have_attribute('cx',x_before_feedback)
        page.screenshot(path=str(OUT/'running-main.png'))
        aside.get_by_label('预览视图').select_option('detail')
        page.screenshot(path=str(OUT/'running-main-detail.png'))
        page.get_by_role('button',name='编辑定位抓取参数').click()
        expect(page.locator('[id="f-gamepad.ads.output_limit_x"]')).to_be_focused()
        behavior_tab(page, '目标规则')
        expect(compact.locator('[data-pose-image]')).to_have_attribute('data-pose-image','run_left')
        shown_x=compact.locator('[data-target]').get_attribute('cx')
        compact.get_by_role('button',name='查看详情').click()
        expect(aside.locator('.scene-poses input[value="run_left"]')).to_be_checked()
        expect(aside.locator('[data-target]')).to_have_attribute('cx',shown_x)
        aside.get_by_label('预览视图').select_option('detail')
        aside.locator('.reference-settings summary').click()
        aside.get_by_label('显示并调整参考点').check()
        joint=aside.get_by_role('button',name='调整头部参考点')
        original=joint.get_attribute('cx');target=aside.locator('[data-target]').get_attribute('cx')
        joint.focus();page.keyboard.press('ArrowRight')
        assert joint.get_attribute('cx')!=original
        assert aside.locator('[data-target]').get_attribute('cx')==target
        aside.get_by_text('参考点数据',exact=True).click()
        expect(aside.get_by_label('演示参考点 JSON')).to_be_visible()
        data=json.loads(aside.get_by_label('演示参考点 JSON').input_value())
        assert data['source']=='manual-demo-points' and len(data['points'])==17
        aside.get_by_role('button',name='恢复参考点').click()
        expect(joint).to_have_attribute('cx',original)
        aside.screenshot(path=str(OUT/'running-detail.png'))
        aside.get_by_label('抓取阶段').select_option('follow')
        aside.locator('.scene-poses input[value="run_right"]').check()
        aside.get_by_role('button',name='目标巡航',exact=True).click()
        page.wait_for_function('lastGeometry.request.pose==="run_right"&&lastGeometry.request.motion')
        page.wait_for_timeout(200)
        opener=aside.get_by_role('button',name='查看实际大小')
        opener.click()
        dialog=page.get_by_role('dialog',name='识别与采集大小')
        expect(dialog.locator('[data-pose-image]')).to_have_attribute('data-pose-image','run_right')
        expect(dialog.locator('input, select, [data-joint]')).to_have_count(0)
        page.wait_for_function('lastGeometry.request.motion===false')
        page.keyboard.press('Escape')
        expect(dialog).to_have_count(0)
        expect(opener).to_be_focused()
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
        expect(aside.locator('.scene-poses input[value="run_right"]')).to_be_checked()
        expect(aside.get_by_label('抓取阶段')).to_have_value('follow')
        expect(aside.get_by_label('当前规则判断')).to_be_visible()
        aside.get_by_role('button',name='目标巡航',exact=True).click()
        page.wait_for_function('lastGeometry.request.motion===true')
        page.get_by_role('button',name='编辑跟枪抓取参数').click()
        behavior_tab(page, '目标规则')
        page.wait_for_function('lastGeometry.request.motion===false')
        compact.get_by_role('button',name='查看详情').click()
        expect(aside.get_by_role('button',name='目标巡航',exact=True)).to_be_visible()
        aside.get_by_role('button',name='目标巡航',exact=True).click()
        page.wait_for_function('lastGeometry.request.motion===true')
        open_page(page, '行为设置');behavior_tab(page, '动作联动')
        page.wait_for_timeout(200)
        calls=page.evaluate('calls.filter(c=>c.command==="geometry").length')
        page.wait_for_timeout(300)
        assert page.evaluate('calls.filter(c=>c.command==="geometry").length')==calls
        open_page(page, '场景试算')
        expect(aside.get_by_role('button',name='目标巡航',exact=True)).to_be_visible()
        layouts=[]
        for width,height in [(1360,940),(824,600)]:
            page.set_viewport_size({'width':width,'height':height})
            aside.get_by_role('button',name='查看实际大小').click()
            dialog=page.get_by_role('dialog',name='识别与采集大小')
            dialog.evaluate("el=>Promise.all(el.getAnimations().map(animation=>animation.finished))")
            box=dialog.bounding_box()
            assert box['x']>=0 and box['y']>=0 and box['x']+box['width']<=width+1 and box['y']+box['height']<=height+1,box
            assert dialog.evaluate('e=>e.scrollWidth<=e.clientWidth+1')
            dialog.screenshot(path=str(OUT/f'dialog-{width}.png'))
            layouts.append(dict(width=width,height=height,dialog=box))
            page.keyboard.press('Escape')
        # Changing the visible profile draft must reach native playback without saving.
        page.set_viewport_size({'width':1360,'height':940})
        open_page(page,'行为设置')
        behavior_tab(page,'控制响应')
        for stage in ('ads','bodylock'):
            page.locator(f'[id="f-gamepad.{stage}.output_limit_x"]').fill('0')
        open_page(page,'场景试算')
        aside.get_by_role('button',name='复位目标').click()
        aside.get_by_role('spinbutton',name='垂直偏差',exact=False).fill('40')
        aside.get_by_role('button',name='演示准星移动').click()
        expect(crosshair).not_to_have_attribute('transform','translate(0,0)')
        aside.get_by_role('button',name='暂停准星移动').click()
        assert crosshair.get_attribute('transform').startswith('translate(0,'), crosshair.get_attribute('transform')
        aside.get_by_role('button',name='复位目标').click()
        direction=aside.get_by_label('巡航方向')
        expect(direction).to_have_value('horizontal')
        direction.select_option('random')
        target=aside.locator('[data-target]')
        y=target.get_attribute('cy')
        aside.get_by_role('button',name='目标巡航',exact=True).click()
        expect(target).not_to_have_attribute('cy',y)
        page.wait_for_function("lastGeometry.request.motion === '2d'")
        reads=page.evaluate("calls.filter(c=>c.command==='geometry').length")
        page.wait_for_timeout(250)
        assert page.evaluate("calls.filter(c=>c.command==='geometry').length")==reads
        aside.get_by_role('button',name='演示准星移动').click()
        page.wait_for_function("calls.some(c=>c.command==='canvas_frames' && c.payload.cruise==='random' && c.payload.speed>0)")
        y=target.get_attribute('cy')
        expect(target).not_to_have_attribute('cy',y)
        profile=page.locator('.profile-select')
        old_id=profile.input_value()
        new_id=created['data']['id']
        begun=page.evaluate("calls.filter(c=>c.command==='canvas_begin').length")
        profile.select_option(new_id)
        expect(aside.get_by_role('button',name='演示准星移动')).to_be_visible()
        expect(crosshair).to_have_attribute('transform','translate(0,0)')
        aside.get_by_role('button',name='演示准星移动').click()
        expect(crosshair).not_to_have_attribute('transform','translate(0,0)')
        beginnings=page.evaluate("calls.filter(c=>c.command==='canvas_begin').map(c=>c.payload.draft)")
        assert len(beginnings)==begun+1 and beginnings[-2]['id']==old_id and beginnings[-1]['id']==new_id
        assert beginnings[-2]['values']['gamepad.bodylock.output_limit_x']==0
        assert beginnings[-1]['values']['gamepad.bodylock.output_limit_x']>0
        assert not page.evaluate('calls.some(c=>["save","start","reload","stop"].includes(c.command))')
        assert not errors,errors
        result=dict(shared_poses=5,compact_detail_state_shared=True,edit_parameters_stops=True,small_target_zoom=True,native_samples=161,motion_geometry_calls=1,
                    parameter_response=True,reference_editing=True,close_stops=True,hidden_stops=True,motion_700ms=motion_ms,layouts=layouts,page_errors=errors)
        (OUT/'results.json').write_text(json.dumps(result,ensure_ascii=False,indent=2),encoding='utf-8')
        print(json.dumps(result,ensure_ascii=False))
        browser.close()

if __name__=='__main__':main()
