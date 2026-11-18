"""Review all exposed field explanations and live display-unit substitution."""
import json
from playwright.sync_api import sync_playwright,expect
from desktop_app.web_service import schema
from project_paths import PROJECT_ROOT

OUT=PROJECT_ROOT/'output/playwright/parameter-help'
BRIDGE="""window.calls=[];window.pywebview={api:{dispatch:async(command,payload={})=>{
 calls.push(command);const r=await fetch('/rpc',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({command,payload})});return r.json();}}};"""

def main():
    fields=schema()
    assert all(f['help'] for f in fields),[f['path'] for f in fields if not f['help']]
    assert all('表示 15%' not in f['help'] and '表示 80%' not in f['help'] for f in fields)
    OUT.mkdir(parents=True,exist_ok=True)
    errors,seen=[],set()
    with sync_playwright() as p:
        browser=p.chromium.launch(channel='msedge',headless=True)
        page=browser.new_page(viewport={'width':1360,'height':940});page.add_init_script(BRIDGE)
        page.on('pageerror',lambda e:errors.append(str(e)))
        page.goto('http://127.0.0.1:8877');expect(page.locator('.save-state')).to_have_text('已保存')
        def audit():
            for detail in page.locator('.disclosure').all():
                if detail.is_visible() and detail.get_attribute('open') is None:detail.locator('summary').click()
            for button in page.get_by_role('button',name='说明：').all():
                if not button.is_visible():continue
                button.click()
                help=page.locator('.field-help');expect(help).to_be_visible()
                text=help.inner_text()
                assert not any(s in text for s in ('$value','undefined','NaN','0.15 表示','0.30 表示')),text
                assert help.evaluate('e=>e.scrollWidth<=e.clientWidth+1')
                seen.add(button.get_attribute('aria-label'))
                numeric=button.locator('xpath=ancestor::*[contains(@class,"field-row")][1]').locator('.number input')
                if numeric.count() and help.locator('.field-help-value').count():
                    unit=numeric.locator('xpath=..').locator('span').inner_text()
                    expected=numeric.input_value()+(('%' if unit=='%' else ' '+unit) if unit else '')
                    expect(help.locator('.field-help-value').first).to_have_text(expected)
                page.keyboard.press('Escape')
        tuning_paths = []
        for tab in ['首次瞄准','持续跟随','输入与手动','目标与识别','开火与压枪']:
            page.get_by_label('调校分类').get_by_role('button',name=tab,exact=True).click();audit()
            tuning_paths += page.locator('.tuning-form :is(input, select)[id^="f-"]').evaluate_all(
                'controls => controls.map(control => control.id.slice(2))')
        tuning_groups = {'首次瞄准','持续跟随','辅助输入','手动介入','目标与识别','人物震动提醒','开火与压枪'}
        expected_paths = sorted(f['path'] for f in fields if f['group'] in tuning_groups)
        assert sorted(tuning_paths) == expected_paths, (tuning_paths, expected_paths)
        page.get_by_role('navigation').get_by_role('button',name='响应曲线',exact=True).click();audit()
        page.get_by_role('button',name='曲线库',exact=True).click()
        page.get_by_role('button',name='新建曲线',exact=True).click();audit()
        page.get_by_role('navigation').get_by_role('button',name='模型与设备',exact=True).click();audit()
        page.get_by_role('button',name='手柄与诊断',exact=True).click();audit()
        page.get_by_role('navigation').get_by_role('button',name='运行反馈',exact=True).click();audit()
        page.get_by_role('navigation').get_by_role('button',name='参数调校',exact=True).click()
        page.get_by_label('调校分类').get_by_role('button',name='输入与手动',exact=True).click()
        entry=page.locator('[id="f-gamepad.ai_aim.manual_intent_begin"]')
        entry.fill('15.25')
        page.get_by_role('button',name='说明：忽略手动意图阈值',exact=True).click()
        help=page.locator('.field-help');expect(help.locator('.field-help-value')).to_have_text('15.25%')
        before=page.evaluate('calls.length')
        def live_value(value):
            entry.evaluate('''(e,v)=>{Object.getOwnPropertyDescriptor(HTMLInputElement.prototype,'value').set.call(e,v);e.dispatchEvent(new Event('input',{bubbles:true}));}''',value)
        live_value('16.5');expect(help.locator('.field-help-value')).to_have_text('16.5%')
        expect(help).to_contain_text('手动转动镜头仍然有效')
        assert page.evaluate('calls.slice('+str(before)+').every(c=>c==="status")')
        page.screenshot(path=str(OUT/'manual-intent.png'))
        live_value('');expect(help.locator('.field-help-value')).to_have_text('未填写')
        live_value('15');page.keyboard.press('Escape')
        page.get_by_label('调校分类').get_by_role('button',name='开火与压枪',exact=True).click()
        page.get_by_role('button',name='说明：开镜后禁火',exact=True).click()
        expect(page.locator('.field-help-value')).to_have_text('0 ms')
        page.screenshot(path=str(OUT/'milliseconds.png'));page.keyboard.press('Escape')
        page.set_viewport_size({'width':824,'height':600});audit()
        assert len(seen)>=35,seen
        assert not errors,errors
        result=dict(schema_fields=len(fields),all_fields_have_help=True,rendered_explanations=len(seen),display_units_match=True,live_draft_value=True,empty_value=True,small_window=True,page_errors=errors)
        (OUT/'results.json').write_text(json.dumps(result,ensure_ascii=False,indent=2),encoding='utf-8')
        print(json.dumps(result,ensure_ascii=False));browser.close()

if __name__=='__main__':main()
