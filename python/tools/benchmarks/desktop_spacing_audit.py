"""Rendered desktop spacing audit; uses only the temporary web test adapter."""
import argparse,json
from playwright.sync_api import sync_playwright,expect
from project_paths import PROJECT_ROOT

BRIDGE="""window.pywebview={api:{dispatch:async(command,payload={})=>{const r=await fetch('/rpc',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({command,payload})});return r.json();}}};"""
MEASURE="""()=>{
 const visible=e=>!!e.getClientRects().length&&getComputedStyle(e).visibility!=='hidden';
 const rect=e=>{const r=e.getBoundingClientRect(),s=getComputedStyle(e);return {x:r.x,y:r.y,width:r.width,height:r.height,padding:[s.paddingTop,s.paddingRight,s.paddingBottom,s.paddingLeft],margin:[s.marginTop,s.marginRight,s.marginBottom,s.marginLeft],lineHeight:s.lineHeight};};
 const elements=selector=>[...document.querySelectorAll(selector)].filter(visible);
 const controls=elements('button:not(select button),select,.number,.text-field').map(e=>({tag:e.tagName,label:e.getAttribute('aria-label')||e.textContent.trim().slice(0,24)||e.id,...rect(e)}));
 const rows=elements('.field-row,.scenario-motion,.observation-toolbar,.curve-use-selectors').map(e=>({label:e.textContent.trim().slice(0,36),...rect(e),controls:[...e.querySelectorAll(':scope > select,:scope > button,:scope > .rowcontrol > .number,:scope > .text-field')].filter(visible).map(c=>({tag:c.tagName,...rect(c)}))}));
 const regions=Object.fromEntries(['.brand','.topbar','.heading','.workspace-fields','.sectionnav','.dialog-content'].map(s=>{const e=document.querySelector(s);return [s,e&&visible(e)?{...rect(e),scrollWidth:e.scrollWidth,clientWidth:e.clientWidth,scrollHeight:e.scrollHeight,clientHeight:e.clientHeight}:null];}));
 const overflow=elements('.workspace,.workspace-fields,.dialog-content,.scenario-sidebar,.field-row,.topbar,.tuning-panel,.algorithm-stage,.scenario-results,.scenario-setup').filter(e=>e.scrollWidth>e.clientWidth+1).map(e=>({class:e.className,scroll:e.scrollWidth,client:e.clientWidth}));
 const alignment=regions['.heading']&&regions['.workspace-fields']?Object.fromEntries([['heading','.heading'],['fields','.workspace-fields']].map(([name,key])=>[name,regions[key].x+parseFloat(regions[key].padding[3])])):null;
 const caption=elements('.window-controls button').map(rect);
 return {regions,controls,rows,overflow,alignment,caption};
}"""

def main():
    parser=argparse.ArgumentParser();parser.add_argument('--label',required=True);parser.add_argument('--verify',action='store_true');args=parser.parse_args()
    out=PROJECT_ROOT/'output/playwright/spacing-audit'/args.label;out.mkdir(parents=True,exist_ok=True)
    rows,errors=[],[]
    with sync_playwright() as p:
        browser=p.chromium.launch(channel='msedge',headless=True)
        page=browser.new_page();page.add_init_script(BRIDGE);page.on('pageerror',lambda e:errors.append(str(e)))
        page.goto('http://127.0.0.1:8877');expect(page.locator('.save-state')).to_have_text('已保存')
        def nav(name):page.get_by_role('navigation').get_by_role('button',name=name,exact=True).click()
        def shot(name,size):
            page.wait_for_timeout(80)
            page.locator('.workspace-fields').evaluate('e=>e.scrollTop=0')
            result=page.evaluate(MEASURE);rows.append({'name':name,'size':size,**result})
            page.screenshot(path=str(out/f'{name}-{size[0]}.png'))
        for size in [(1360,900),(1024,768),(824,600)]:
            page.set_viewport_size({'width':size[0],'height':size[1]})
            nav('参数调校')
            for i,name in enumerate(['首次瞄准','持续跟随','输入与手动','目标与识别','开火与压枪','效果与决策']):
                page.get_by_label('调校分类').get_by_role('button',name=name,exact=True).click();shot(f'tuning-{i}',size)
            nav('响应曲线')
            for i,name in enumerate(['转译设置','曲线库']):
                page.get_by_role('button',name=name,exact=True).click();shot(f'curves-{i}',size)
            page.get_by_role('button',name='制作融合曲线',exact=True).click();shot('curve-compose',size)
            page.get_by_role('button',name='返回曲线库',exact=True).click()
            nav('配置管理');shot('profiles',size)
            page.get_by_role('button',name='新建配置',exact=True).click();shot('dialog-create',size);page.keyboard.press('Escape')
            nav('模型与设备');shot('devices-capture',size)
            page.get_by_role('button',name='手柄与诊断',exact=True).click();shot('devices-input',size)
            page.get_by_role('button',name='模型与采集',exact=True).click()
            nav('运行反馈');shot('feedback',size)
            page.get_by_role('button',name='查看运行日志',exact=True).click();shot('dialog-logs',size);page.keyboard.press('Escape')
            nav('参数调校');page.get_by_label('调校分类').get_by_role('button',name='首次瞄准',exact=True).click()
            page.get_by_role('button',name='打开观察窗口',exact=True).click();shot('dialog-observation',size);page.keyboard.press('Escape')
            page.get_by_role('button',name='说明：横向输出上限',exact=True).click();shot('popover-help',size);page.keyboard.press('Escape')
        result={'states':rows,'page_errors':errors}
        (out/'measurements.json').write_text(json.dumps(result,ensure_ascii=False,indent=2),encoding='utf-8')
        if args.verify:
            assert not errors,errors
            for row in rows:
                assert not row['overflow'],(row['name'],row['size'],row['overflow'])
                positions=list(row['alignment'].values())
                assert max(positions)-min(positions)<1,(row['name'],row['alignment'])
                assert abs(row['regions']['.brand']['height']-row['regions']['.topbar']['height'])<1,row['regions']
                caption=row['caption']
                assert len(caption)==3 and all(c['width']==48 and c['y']==0 for c in caption),caption
                assert abs(caption[-1]['x']+caption[-1]['width']-row['size'][0])<1,caption
                for controls in row['rows']:
                    if controls['label'].startswith(('播放移动','暂停移动')):
                        heights=[c['height'] for c in controls['controls']]
                        assert max(heights)-min(heights)<1,controls
        print(json.dumps({'states':len(rows),'overflows':[{'name':r['name'],'size':r['size'],'overflow':r['overflow']} for r in rows if r['overflow']],'page_errors':errors},ensure_ascii=False))
        browser.close()

if __name__=='__main__':main()
