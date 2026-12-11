"""Exercise the actual Edge WebView2 host on the private GUI test desktop."""
import json
from pathlib import Path
import sys
import tempfile
import time
from datetime import datetime, timedelta, timezone
from unittest.mock import patch
from project_paths import PROJECT_ROOT
from desktop_app.test_desktop import require_isolated_gui
from desktop_app.web_host import UI_URL, launch
from desktop_app.web_service import WorkspaceService
sys.path.insert(0,str(PROJECT_ROOT/'python/tests'))
from test_desktop_web_service import TestRuntime


def main():
    require_isolated_gui()
    failure=[]
    with tempfile.TemporaryDirectory(prefix='desktop-host-check-') as folder:
        service=WorkspaceService(folder,TestRuntime(),curve_source=PROJECT_ROOT)
        result=service.dispatch('create',{'name':'宿主桥接验证'})
        if not result['ok']:raise RuntimeError(result['error'])
        def check(window,_):
            try:
                def wait_for(selector):
                    deadline=time.monotonic()+5
                    while time.monotonic()<deadline:
                        if window.evaluate_js('!!document.querySelector(' + json.dumps(selector) + ')'):
                            return
                        time.sleep(.02)
                    raise AssertionError(selector)

                deadline=time.monotonic()+25
                while time.monotonic()<deadline:
                    state=window.evaluate_js('({title:document.title,text:document.body.innerText,bridge:!!window.pywebview?.api})')
                    if state and '宿主桥接验证' in state['text']:break
                    time.sleep(.2)
                else:raise RuntimeError('WebView2 did not bootstrap: '+str(state))
                assert window.evaluate_js('location.href') == UI_URL
                assert window.native.Controls.Find('startupSkeleton', False).Length == 0
                picker=window.evaluate_js("({supported:CSS.supports('appearance','base-select'),appearance:getComputedStyle(document.querySelector('select')).appearance})")
                assert picker == {'supported':True,'appearance':'base-select'}, picker
                wait_for('.sectionnav button.active')
                motion_contract=window.evaluate_js('''(() => {
                    const nav=document.querySelector('.sectionnav');
                    const indicator=getComputedStyle(nav,'::after');
                    const active=nav.querySelector(':scope > button.active');
                    const select=document.getElementById('launch-mode');
                    const selectPicker=getComputedStyle(select,'::picker(select)');
                    return {
                        anchor:CSS.supports('position-anchor','--behavior-selection'),
                        discrete:CSS.supports('transition-behavior','allow-discrete'),
                        indicator:indicator.content!=='none' && parseFloat(indicator.transitionDuration)>0,
                        activeBg:getComputedStyle(active).backgroundColor,
                        pickerBehavior:selectPicker.transitionBehavior,
                    };
                })()''')
                assert motion_contract['anchor'] and motion_contract['discrete'] and motion_contract['indicator'], motion_contract
                assert motion_contract['activeBg']=='rgba(0, 0, 0, 0)', motion_contract
                assert 'allow-discrete' in motion_contract['pickerBehavior'], motion_contract
                window.run_js('''(() => {
                    const image=new Image(); image.onload=()=>window.poseAsset={width:image.naturalWidth,height:image.naturalHeight};
                    image.onerror=()=>window.poseAsset={error:true};
                    image.src=document.querySelector('[data-pose-image] image').href.baseVal;
                })()''')
                deadline=time.monotonic()+5
                while time.monotonic()<deadline:
                    asset=window.evaluate_js('window.poseAsset||null')
                    if asset:break
                    time.sleep(.05)
                assert asset and asset.get('width',0)>0,asset
                layouts=[]
                for page_name in ['行为设置','配置曲线','曲线库','场景试算','运行反馈']:
                    window.evaluate_js('Array.from(document.querySelectorAll("nav button")).find(e=>e.textContent===' + json.dumps(page_name) + ').click()')
                    if page_name == '曲线库':
                        wait_for('.curve-workspace table tbody tr')
                    if page_name == '配置曲线':
                        wait_for('#input-curve:not(:disabled)')
                        wait_for('#ai-curve:not(:disabled)')
                    time.sleep(.2)
                    layout=window.evaluate_js('''(() => {
                        const outer=document.querySelector('.viewport');
                        const body=document.querySelector('.workspace-fields');
                        return {width:innerWidth,height:innerHeight,
                            outer:[outer.scrollHeight,outer.clientHeight],
                            body:[body.scrollHeight,body.clientHeight]};
                    })()''')
                    assert all(layout[key][0]<=layout[key][1]+1 for key in ['outer','body']), (page_name,layout)
                    layouts.append({'page':page_name,**layout})
                window.evaluate_js('Array.from(document.querySelectorAll("nav button")).find(e=>e.textContent==="运行反馈").click()')
                wait_for('#input-device')
                assert not window.evaluate_js('!!document.querySelector("#prevent-double-input")')
                window.evaluate_js('document.querySelector(".device-diagnostics summary").click()')
                time.sleep(.3)
                def capture_ui():
                    return window.evaluate_js('''(() => {const e=document.getElementById('performance-capture');
                        return {checked:e.checked,disabled:e.disabled,visible:e.getBoundingClientRect().height>0};})()''')
                assert capture_ui()==dict(checked=False,disabled=False,visible=True), capture_ui()
                def fake_collectors(root, enabled):
                    base=Path(root)/'output/gui-capture'
                    base.mkdir(parents=True,exist_ok=True)
                    marker=Path(root)/'runs/desktop/long-capture.json'
                    marker.parent.mkdir(parents=True,exist_ok=True)
                    marker.write_text(json.dumps(dict(enabled=enabled,directory=str(base),
                        expires_utc=(datetime.now(timezone.utc)+timedelta(hours=12)).isoformat())))
                    (base/'monitor-health.json').write_text('{"gpu_running":true,"presentmon_running":true}')
                with patch('desktop_app.web_service.set_capture_enabled',side_effect=fake_collectors) as setter:
                    for enabled in (True,False):
                        window.evaluate_js('document.getElementById("performance-capture").click()')
                        deadline=time.monotonic()+5
                        while time.monotonic()<deadline:
                            if capture_ui()['checked']==enabled:break
                            time.sleep(.1)
                        else:raise RuntimeError('Capture toggle did not update')
                        setter.assert_called_with(Path(folder).resolve(),enabled)
                service.manager.record={'process_id':123,'profile_id':service.repo.entries()[0]['id']}
                deadline=time.monotonic()+5
                while time.monotonic()<deadline:
                    if capture_ui()['disabled']:break
                    time.sleep(.1)
                else:raise RuntimeError('Capture toggle remained editable during runtime')
                service.manager.record=None
                window.evaluate_js('Array.from(document.querySelectorAll("nav button")).find(e=>e.textContent==="行为设置").click()')
                wait_for('.behavior-toolbar')
                window.evaluate_js('Array.from(document.querySelectorAll("button")).find(e=>e.textContent==="动作联动").click()')
                time.sleep(.2)
                haptics=window.evaluate_js('''(() => {
                    const enabled=document.getElementById('f-gamepad.detection_haptics.enabled');
                    const strength=document.getElementById('f-gamepad.detection_haptics.strength');
                    return {enabled:enabled.checked,strength:strength.value,
                        visible:enabled.getBoundingClientRect().height>0 && strength.getBoundingClientRect().height>0};
                })()''')
                assert haptics=={'enabled':False,'strength':'24','visible':True}, haptics
                window.evaluate_js('Array.from(document.querySelectorAll("button")).find(e=>e.textContent==="画面感知").click()')
                wait_for('[aria-label="敌方标识颜色色盘"]')
                palette=window.evaluate_js('''(() => {
                    const input=document.querySelector('[aria-label="敌方标识颜色色盘"]');
                    return {type:input.type,value:input.value};
                })()''')
                assert palette=={'type':'color','value':'#ff00ff'}, palette
                for color in ('#00ff00','#ff00ff'):
                    window.evaluate_js('''(() => {
                        const input=document.querySelector('[aria-label="敌方标识颜色色盘"]');
                        Object.getOwnPropertyDescriptor(HTMLInputElement.prototype,'value').set.call(input,''' + json.dumps(color) + ''');
                        input.dispatchEvent(new Event('input',{bubbles:true}));
                    })()''')
                    actual=window.evaluate_js('document.getElementById("f-runtime.vision.enemy_marker_color").value')
                    assert actual==color.upper(), actual
                window.evaluate_js('Array.from(document.querySelectorAll("button")).find(e=>e.textContent==="目标规则").click()')
                wait_for('.preview-details-link')
                window.evaluate_js('document.querySelector(".preview-details-link").click()')
                wait_for('.actual-size-trigger:enabled')
                window.evaluate_js('document.querySelector(".actual-size-trigger").click()')
                time.sleep(.2)
                observation=window.evaluate_js('''(() => {
                    const svg=document.querySelector('.actual-size-surface svg');
                    const matrix=svg.getScreenCTM();
                    return {viewBox:svg.getAttribute('viewBox'),equalScale:Math.abs(matrix.a-matrix.d)<1e-6};
                })()''')
                assert observation=={'viewBox':'-320 -256 640 512','equalScale':True}, observation
                window.evaluate_js('document.querySelector("[aria-label=\\"关闭实际大小窗口\\"]").click()')
                window.evaluate_js('Array.from(document.querySelectorAll("nav button")).find(e=>e.textContent==="行为设置").click()')
                wait_for('.behavior-toolbar')
                window.evaluate_js('Array.from(document.querySelectorAll("button")).find(e=>e.textContent==="动作联动").click()')
                wait_for('[id="f-gamepad.detection_haptics.enabled"]')
                window.evaluate_js('''(() => {
                    document.getElementById('f-gamepad.detection_haptics.enabled').click();
                    const input=document.getElementById('f-gamepad.detection_haptics.strength');
                    Object.getOwnPropertyDescriptor(HTMLInputElement.prototype,'value').set.call(input,'42');
                    input.dispatchEvent(new Event('input',{bubbles:true}));
                })()''')
                time.sleep(.2)
                window.evaluate_js('document.dispatchEvent(new KeyboardEvent("keydown",{key:"s",ctrlKey:true,bubbles:true}))')
                deadline=time.monotonic()+10
                while time.monotonic()<deadline:
                    # Save is asynchronous. A directory scan can overlap the
                    # profile replacement; inspect the completed snapshot in
                    # this existing wait instead of indexing a transient list.
                    entries=service.repo.entries()
                    saved=entries[0]['config'].get('gamepad',{}).get('detection_haptics',{}) if entries else {}
                    if saved.get('enabled') is True and abs(saved.get('strength',0)-.42)<1e-6:break
                    time.sleep(.1)
                else:raise RuntimeError('WebView2 haptics controls did not persist: '+str(saved))
                # Repository persistence precedes the asynchronous bridge reply.
                # Wait for React to re-enable navigation before clicking it.
                deadline=time.monotonic()+5
                while time.monotonic()<deadline:
                    if window.evaluate_js('''(() => {const e=Array.from(document.querySelectorAll("button")).find(e=>e.textContent==="控制响应");return !!e && !e.matches(':disabled');})()'''):break
                    time.sleep(.05)
                else:raise RuntimeError('Save bridge did not re-enable tuning navigation')
                window.evaluate_js('Array.from(document.querySelectorAll("button")).find(e=>e.textContent==="控制响应").click()')
                time.sleep(.2)
                window.evaluate_js("document.querySelector('[aria-label=\"当前配置\"]').focus()")
                window.evaluate_js('''(() => {
                    const input=document.querySelector('input[id="f-gamepad.ads.output_limit_x"]');
                    Object.getOwnPropertyDescriptor(HTMLInputElement.prototype,'value').set.call(input,'44');
                    input.dispatchEvent(new Event('input',{bubbles:true}));
                })()''')
                deadline=time.monotonic()+5
                while time.monotonic()<deadline:
                    if window.evaluate_js('document.querySelector(".save-state")?.textContent === "未保存"'):break
                    time.sleep(.1)
                else:raise RuntimeError('Native host did not register draft edit')
                window.destroy()  # Exercise the native closing event, not only JS.
                deadline=time.monotonic()+5
                while time.monotonic()<deadline:
                    if window.evaluate_js('!!document.querySelector("[role=dialog]")'):break
                    time.sleep(.1)
                else:raise RuntimeError('Native close did not protect unsaved draft')
                window.evaluate_js('Array.from(document.querySelectorAll("[role=dialog] button")).find(e=>e.textContent==="取消").click()')
                print(json.dumps({'webview2_bootstrap':True,'title':state['title'],'bridge':state['bridge'],
                    'profile_loaded':True,'native_close_guard':True,'directional_haptics_saved':True,'styled_select':picker,
                    'motion_contract':motion_contract,
                    'capture_toggle_and_running_guard':True,'palette_and_observation':True,'layouts':layouts}),flush=True)
            except Exception as error:failure.append(error)
            finally:window.run_js('window.pywebview.api.dispatch("window_close")')
        launch(folder,service=service,ready=check)
    if failure:raise failure[0]


if __name__=='__main__':main()
