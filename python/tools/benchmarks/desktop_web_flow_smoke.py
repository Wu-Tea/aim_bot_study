"""Configuration flow regression against desktop_web_test_server's temporary data."""
import json
from playwright.sync_api import sync_playwright, expect
from desktop_test_navigation import behavior_tab, open_page
from project_paths import PROJECT_ROOT

OUT = PROJECT_ROOT / 'output/playwright/config-flow'
BRIDGE = """window.pywebview={api:{dispatch:async(command,payload={})=>{
 const response=await fetch('/rpc',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({command,payload})});
 const result=await response.json();
 if(command==='bootstrap' && result.ok) window.testBootstrap=result.data;
 return result;
}}};"""


def main():
    OUT.mkdir(parents=True,exist_ok=True)
    checks, calls, errors = [], [], []
    with sync_playwright() as p:
        browser=p.chromium.launch(channel='msedge',headless=True)
        page=browser.new_page(viewport={'width':1360,'height':900})
        page.add_init_script(BRIDGE)
        page.on('pageerror',lambda e:errors.append(str(e)))
        page.on('request',lambda r:calls.append(r.post_data_json) if r.method=='POST' and r.url.endswith('/rpc') else None)
        page.goto('http://127.0.0.1:8877')
        expect(page.locator('.save-state')).to_have_text('已保存')
        nav = lambda name: open_page(page, name)
        save=page.get_by_role('button',name='保存配置',exact=True)
        expect(save).to_have_count(0)
        expect(page.get_by_role('button',name='停止',exact=True)).to_have_count(0)
        field=page.locator('[id="f-gamepad.ads.output_limit_x"]')
        behavior_tab(page, '控制响应')
        original=field.input_value()
        field.fill('44')
        expect(save).to_be_enabled()
        page.screenshot(path=str(OUT/'after-save-action.png'))
        save.click()
        expect(page.locator('.save-state')).to_have_text('已保存')
        assert not any(c['command']=='start' for c in calls)
        saved=[c for c in calls if c['command']=='save'][-1]
        assert saved['payload']['apply'] is False
        page.reload();behavior_tab(page, '控制响应');expect(field).to_have_value('44')
        field.fill(original);save.click();expect(page.locator('.save-state')).to_have_text('已保存')
        checks.append('Idle save appears when changed and persists without a model, start or apply request')
        # A hidden invalid basic field must be revealed, focused and described.
        field.fill('')
        behavior_tab(page, '目标规则')
        before=len([c for c in calls if c['command']=='save'])
        save.click()
        expect(field).to_be_visible();expect(field).to_be_focused()
        expect(page.locator('.sectionnav button.active')).to_have_text('控制响应')
        expect(field).to_have_attribute('aria-invalid','true')
        assert field.get_attribute('aria-describedby')
        assert len([c for c in calls if c['command']=='save'])==before
        page.screenshot(path=str(OUT/'after-invalid-focus.png'))
        field.fill(original)
        checks.append('Save locates a hidden invalid field without sending an invalid save request')
        # Use the schema to exercise a collapsed advanced field and device page.
        page.get_by_role('button',name='动作联动',exact=True).click()
        page.get_by_text('连发时序',exact=True).click()
        advanced_input=page.get_by_role('spinbutton',name='单次按住时长',exact=True)
        old=advanced_input.input_value();advanced_input.fill('')
        nav('运行反馈');page.keyboard.press('Control+s')
        expect(advanced_input).to_be_visible();expect(advanced_input).to_be_focused()
        expect(page.locator('.sectionnav button.active')).to_have_text('动作联动')
        advanced_input.fill(old)
        behavior_tab(page, '画面感知')
        width=page.get_by_role('spinbutton',name='捕获宽度',exact=True)
        old_width=width.input_value();width.fill('1')
        behavior_tab(page, '目标规则');save.click()
        expect(width).to_be_visible();expect(width).to_be_focused()
        width.fill(old_width)
        expect(page.locator('.notice.error')).to_have_count(0)
        checks.append('Error recovery opens folded advanced fields and switches to device settings')
        nav('曲线库')
        page.locator('.profiletable tbody .table-name').first.click()
        page.get_by_role('button',name='返回曲线库',exact=True).click()
        expect(page.get_by_role('button',name='新建曲线',exact=True)).to_be_enabled()
        expect(page.locator('.curve-library-editor')).to_have_count(0)
        page.get_by_role('button',name='新建曲线',exact=True).click()
        page.get_by_role('combobox',name='选择控制点',exact=True).select_option('0')
        page.get_by_role('button',name='插入点',exact=True).click()
        point=page.get_by_role('spinbutton',name='控制点响应 %',exact=True)
        point.fill('35')
        expect(page.get_by_role('button',name='保存曲线',exact=True)).to_be_disabled()
        expect(page.get_by_role('button',name='转译设置',exact=True)).to_have_count(0)
        page.get_by_role('button',name='返回曲线库',exact=True).click()
        expect(page.get_by_role('table')).to_be_visible()
        expect(page.get_by_role('button',name='继续编辑',exact=True)).to_be_visible()
        nav('行为设置');nav('曲线库')
        expect(page.get_by_role('table')).to_be_visible()
        page.get_by_role('button',name='继续编辑',exact=True).click()
        expect(point).to_have_value('35')
        page.get_by_role('button',name='返回曲线库',exact=True).click()
        expect(page.get_by_role('table')).to_be_visible()
        page.get_by_role('button',name='继续编辑',exact=True).click()
        nav('配置曲线')
        expect(page.get_by_role('heading',name='配置曲线',exact=True)).to_be_visible()
        nav('曲线库')
        expect(point).to_have_value('35')
        page.screenshot(path=str(OUT/'after-pending-curve.png'))
        page.get_by_role('button',name='应用点位',exact=True).click()
        expect(page.get_by_role('button',name='保存曲线',exact=True)).to_be_enabled()
        page.get_by_role('button',name='曲线操作',exact=True).click()
        page.get_by_role('menuitem',name='放弃修改',exact=True).click()
        page.get_by_role('button',name='确认放弃',exact=True).click()
        checks.append('Library point edits survive navigation and block saving until applied')
        profile=page.locator('.profile-select')
        original_id=profile.input_value()
        nav('配置管理')
        page.get_by_role('button',name='新建配置',exact=True).click()
        dialog=page.get_by_role('dialog')
        dialog.get_by_role('textbox',name='名称').fill('流程验证副本')
        dialog.get_by_role('textbox',name='名称').press('Enter')
        expect(dialog).to_have_count(0)
        new_id=profile.input_value()
        assert new_id != original_id
        profile.select_option(original_id)
        expect(page.get_by_role('heading',name='行为设置',exact=True)).to_be_visible()
        behavior_tab(page, '控制响应');field.fill('42')
        profile.select_option(new_id)
        expect(field).to_have_value('100')
        profile.select_option(original_id)
        expect(field).to_have_value('42')
        field.fill(original)
        checks.append('The top profile selector switches independent configuration drafts')
        nav('曲线库')
        page.get_by_role('button',name='新建曲线',exact=True).click()
        curve_name=page.get_by_label('库中曲线名称',exact=True)
        curve_name.fill('跨配置曲线草稿')
        profile.select_option(new_id)
        expect(curve_name).to_have_value('跨配置曲线草稿')
        page.get_by_role('button',name='曲线操作',exact=True).click()
        page.get_by_role('menuitem',name='放弃修改',exact=True).click()
        page.get_by_role('button',name='确认放弃',exact=True).click()
        profile.select_option(original_id)
        checks.append('A library draft survives configuration changes')
        # Overlay a running status for UI-only ownership cases. Never start an actuator.
        active_id=page.locator('.profile-select').input_value()
        page.add_init_script('''const original=window.pywebview.api.dispatch;
        window.pywebview.api.dispatch=async(command,payload)=>{
          const result=await original(command,payload);
          if(command==='status' && result.ok) {
            result.data.phase='running';result.data.record={profile_id:ACTIVE,process_id:123};
          }
          return result;
        };'''.replace('ACTIVE',json.dumps(active_id)))
        page.reload()
        expect(page.get_by_role('button',name='保存并应用',exact=True)).to_be_visible()
        expect(save).to_have_count(0)
        other_id=page.locator('.profile-select option').evaluate_all('(es)=>es.find(e=>e.value!=='+json.dumps(active_id)+').value')
        page.locator('.profile-select').select_option(other_id)
        expect(save).to_have_count(0)
        behavior_tab(page, '控制响应');field.fill('43')
        expect(save).to_be_visible()
        expect(page.get_by_role('button',name='设置识别模型',exact=True)).to_be_visible()
        expect(page.locator('.run-state')).to_have_text('运行中')
        expect(page.locator('.runtime-profile')).to_have_text('运行配置：交互验证')
        page.set_viewport_size({'width':840,'height':640})
        expect(page.get_by_role('button',name='设置识别模型',exact=True).locator('svg')).to_be_visible()
        expect(page.locator('.runtime-strip')).to_be_visible()
        assert page.locator('.top-actions').evaluate('(e)=>e.getBoundingClientRect().right<=innerWidth')
        page.screenshot(path=str(OUT/'after-other-profile-840.png'))
        checks.append('Running profile keeps Apply; editing another profile exposes Save without switching runtime')
        assert not errors,errors
        result={'checks':checks,'page_errors':errors}
        (OUT/'results.json').write_text(json.dumps(result,ensure_ascii=False,indent=2),encoding='utf-8')
        print(json.dumps(result,ensure_ascii=False))
        browser.close()


if __name__=='__main__':main()
