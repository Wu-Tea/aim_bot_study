"""Return paths against desktop_web_test_server's isolated, non-actuating data."""
import json
import time
from pathlib import Path
from playwright.sync_api import sync_playwright, expect
from desktop_test_navigation import BEHAVIOR_TABS, open_page
from project_paths import PROJECT_ROOT

OUT = PROJECT_ROOT / 'output/playwright/navigation'
BRIDGE = """window.pywebview={api:{dispatch:async(command,payload={})=>{
 // Simulate cancelling the native model file picker; do not depend on a model.
 if(command==='model') return {ok:true,data:null};
 const r=await fetch('/rpc',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({command,payload})});
 return await r.json();}}};"""


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    checks, errors = [], []
    with sync_playwright() as p:
        browser = p.chromium.launch(channel='msedge', headless=True)
        page = browser.new_page(viewport={'width':1348,'height':928})
        page.add_init_script(BRIDGE)
        page.on('pageerror', lambda e: errors.append(str(e)))
        for index in range(8):
            result = page.request.post(
                'http://127.0.0.1:8877/rpc',
                data={'command': 'create', 'payload': {'name': f'列表验证 {index + 1}'}},
            ).json()
            assert result['ok'], result
        page.goto('http://127.0.0.1:8877')
        expect(page.locator('.save-state')).to_have_text('已保存')
        nav = lambda name: open_page(page, name)
        button = lambda name: (page.get_by_label('行为分类') if name in BEHAVIOR_TABS else page).get_by_role('button', name=name, exact=True)
        heading = lambda name: expect(page.get_by_role('heading', name=name, exact=True)).to_be_visible()

        nav('行为设置')
        heading('行为设置')
        button('控制响应').click()
        value = page.locator('[id="f-gamepad.ads.output_limit_x"]')
        old = value.input_value(); value.fill('47')
        profile = page.locator('.profile-select')
        selected_id = profile.input_value()
        nav('配置管理')
        heading('配置管理')
        expect(page.get_by_role('cell', name='交互验证', exact=True)).to_be_visible()
        expect(page.get_by_role('button', name='编辑配置：', exact=False)).to_have_count(0)
        expect(profile).to_have_value(selected_id)
        button('返回行为设置').click()
        expect(value).to_have_value('47'); value.fill(old)
        button('目标规则').click()
        expect(button('打开观察窗口')).to_be_enabled()
        page.screenshot(path=str(OUT/'profile-return.png'))
        nav('配置管理')
        button('新建配置').click()
        dialog = page.get_by_role('dialog')
        dialog.get_by_role('textbox', name='名称').fill('返回流程验证' + str(time.time_ns())[-6:])
        dialog.get_by_role('button', name='创建配置', exact=True).click()
        heading('行为设置'); expect(button('画面感知')).to_have_attribute('aria-pressed','true'); button('返回配置管理').click(); heading('配置管理')
        checks.append('Configuration management preserves the selected profile and draft; new-profile setup returns to the list')

        nav('行为设置');button('目标规则').click()
        page.locator('.top-actions').get_by_role('button',name='选择模型',exact=True).click()
        heading('行为设置');button('返回目标规则').click()
        expect(page.locator('.sectionnav button.active')).to_have_text('目标规则')
        checks.append('Cancelled model selection returns to the originating tuning tab')

        button('控制响应').click()
        button('控制响应').click()
        value = page.locator('[id="f-gamepad.ads.output_limit_x"]')
        old = value.input_value();value.fill('')
        nav('运行反馈');page.keyboard.press('Control+s')
        expect(value).to_be_focused();heading('行为设置')
        value.fill(old);button('返回运行反馈').click();heading('运行反馈')
        checks.append('Validation detour has a return to the page that requested saving')

        nav('曲线库');button('制作融合曲线').click()
        page.get_by_label('基准曲线 A',exact=True).select_option('builtin:cod_linear_legacy.json')
        page.get_by_label('目标曲线 B',exact=True).select_option('builtin:cod_dynamic_legacy.json')
        button('计算转译曲线').click()
        expect(page.locator('#translationCurve')).to_be_visible()
        path = page.locator('#translationCurve').get_attribute('d')
        page.get_by_label('计算结果名称',exact=True).fill('未保存的融合草稿')
        page.get_by_label('验证输入',exact=False).fill('35')
        button('返回曲线库').click();expect(page.get_by_role('table')).to_be_visible()
        nav('行为设置');nav('曲线库')
        button('继续制作融合曲线').click()
        expect(page.get_by_label('计算结果名称',exact=True)).to_have_value('未保存的融合草稿')
        expect(page.get_by_label('验证输入',exact=False)).to_have_value('35')
        assert page.locator('#translationCurve').get_attribute('d') == path
        button('返回曲线库').click();expect(page.get_by_role('table')).to_be_visible()
        button('继续制作融合曲线').click()
        expect(page.locator('#translationCurve')).to_be_visible()
        page.screenshot(path=str(OUT/'composition-return.png'))
        checks.append('The curve library preserves fusion inputs, result, name and probe across pages')

        nav('行为设置');button('目标规则').click();button('打开观察窗口').click()
        expect(page.get_by_role('dialog',name='范围观察')).to_be_visible()
        button('关闭观察窗口').click();expect(page.get_by_role('dialog')).to_have_count(0)
        expect(button('打开观察窗口')).to_be_focused()
        nav('运行反馈');button('查看运行日志').click()
        expect(dialog).to_be_visible();dialog.get_by_role('button',name='关闭',exact=True).click()
        expect(dialog).to_have_count(0);heading('运行反馈')
        for label in ['编辑完整配置…','重新载入已保存内容…','恢复初始参数…']:
            button('当前配置设置').click();page.get_by_role('menuitem',name=label,exact=True).click()
            expect(dialog).to_be_visible()
            if label == '编辑完整配置…': page.keyboard.press('Escape')
            else: dialog.get_by_role('button',name='取消',exact=True).click()
            expect(dialog).to_have_count(0);heading('运行反馈')
        nav('配置管理');button('新建配置').click();button('关闭对话框').click()
        expect(dialog).to_have_count(0);heading('配置管理')
        checks.append('Observation, logs, raw config, reload, reset and create dialogs all have working exits')
        # A short window makes the real profile list scroll without fake layout.
        page.set_viewport_size({'width':1024,'height':400})
        page.locator('.workspace-fields').evaluate('e=>e.scrollTop=e.scrollHeight')
        scroll = page.locator('.workspace-fields').evaluate('e=>e.scrollTop')
        assert scroll > 0
        nav('手柄绑定');button('返回配置管理').click()
        assert abs(page.locator('.workspace-fields').evaluate('e=>e.scrollTop')-scroll)<1
        checks.append('Returning from controller bindings restores the configuration list scroll position')
        assert not errors, errors
        (OUT/'results.json').write_text(json.dumps({'checks':checks,'page_errors':errors},ensure_ascii=False,indent=2),encoding='utf-8')
        print(json.dumps({'checks':checks,'page_errors':errors},ensure_ascii=False))
        browser.close()


if __name__ == '__main__':
    main()
