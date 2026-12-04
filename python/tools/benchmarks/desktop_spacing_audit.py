"""Rendered desktop spacing audit; uses only the temporary web test adapter."""
import argparse,json
from playwright.sync_api import sync_playwright,expect
from desktop_test_navigation import BEHAVIOR_TABS, behavior_tab, open_page
from project_paths import PROJECT_ROOT

BRIDGE="""window.pywebview={api:{dispatch:async(command,payload={})=>{
 if(command==='devices') return {ok:true,data:[{id:'test-controller',name:'DualSense Edge Wireless Controller'}]};
 const r=await fetch('/rpc',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({command,payload})});
 return r.json();
}}};"""
MEASURE="""()=>{
 const visible=e=>!!e.getClientRects().length&&getComputedStyle(e).visibility!=='hidden';
 const rect=e=>{const r=e.getBoundingClientRect(),s=getComputedStyle(e);return {x:r.x,y:r.y,width:r.width,height:r.height,padding:[s.paddingTop,s.paddingRight,s.paddingBottom,s.paddingLeft],margin:[s.marginTop,s.marginRight,s.marginBottom,s.marginLeft],lineHeight:s.lineHeight};};
 const elements=selector=>[...document.querySelectorAll(selector)].filter(visible);
 const controls=elements('button:not(select button),select,.number,.text-field').map(e=>({tag:e.tagName,label:e.getAttribute('aria-label')||e.textContent.trim().slice(0,24)||e.id,...rect(e)}));
 const rows=elements('.field-row,.scenario-motion,.observation-toolbar,.curve-use-selectors').map(e=>({label:e.textContent.trim().slice(0,36),...rect(e),controls:[...e.querySelectorAll(':scope > select,:scope > button,:scope > .rowcontrol > .number,:scope > .text-field')].filter(visible).map(c=>({tag:c.tagName,...rect(c)}))}));
 const regions=Object.fromEntries(['.brand','.topbar','.heading','.workspace-fields','.sectionnav','.dialog-content'].map(s=>{const e=document.querySelector(s);return [s,e&&visible(e)?{...rect(e),scrollWidth:e.scrollWidth,clientWidth:e.clientWidth,scrollHeight:e.scrollHeight,clientHeight:e.clientHeight}:null];}));
 const overflow=elements('.workspace,.workspace-fields,.dialog-content,.scenario-sidebar,.field-row,.topbar,.runtime-strip,.tuning-panel,.controller-settings,.algorithm-stage,.scenario-results,.scenario-setup').filter(e=>e.scrollWidth>e.clientWidth+1).map(e=>({class:e.className,scroll:e.scrollWidth,client:e.clientWidth}));
 const alignment=regions['.heading']&&regions['.workspace-fields']?Object.fromEntries([['heading','.heading'],['fields','.workspace-fields']].map(([name,key])=>[name,regions[key].x+parseFloat(regions[key].padding[3])])):null;
 const caption=elements('.window-controls button').map(rect);
 const tuning=elements('.tuning-panel,.scenario-preview').map(e=>({
   ...rect(e), numberRight:[...e.querySelectorAll('.number')].filter(visible).map(c=>c.getBoundingClientRect().right),
 }));
 const preview=elements('.preview-surface')[0];
 const demo=preview&&{width:preview.clientWidth, diameter:preview.querySelector('[data-range]')?.getBoundingClientRect().width};
 const devicePanel=elements('.controller-settings')[0];
 const device=devicePanel&&{
   card:rect(devicePanel), labels:[...devicePanel.querySelectorAll('.field-label')].map(rect),
   select:rect(devicePanel.querySelector('select')), refresh:rect(devicePanel.querySelector('.icon-button')),
   index:rect(devicePanel.querySelector('.number')),
 };
 return {regions,controls,rows,overflow,alignment,caption,tuning,demo,device};
}"""

def main():
    parser=argparse.ArgumentParser();parser.add_argument('--label',required=True);parser.add_argument('--verify',action='store_true');args=parser.parse_args()
    out=PROJECT_ROOT/'output/playwright/spacing-audit'/args.label;out.mkdir(parents=True,exist_ok=True)
    rows,errors=[],[]
    with sync_playwright() as p:
        browser=p.chromium.launch(channel='msedge',headless=True)
        page=browser.new_page();page.add_init_script(BRIDGE);page.on('pageerror',lambda e:errors.append(str(e)))
        page.goto('http://127.0.0.1:8877');expect(page.locator('.save-state')).to_have_text('已保存')
        def nav(name):open_page(page, name)
        def shot(name,size):
            page.wait_for_function("""!document.getAnimations().some(({effect, playState}) =>
                playState === 'running' && effect?.target?.matches('.workspace,.tuning-layout'))""")
            if name=='tuning-1':
                expect(page.locator('.scenario-preview [data-target]')).to_be_visible()
            page.locator('.workspace-fields').evaluate('e=>e.scrollTop=0')
            result=page.evaluate(MEASURE);rows.append({'name':name,'size':size,**result})
            page.screenshot(path=str(out/f'{name}-{size[0]}.png'))
        for size in [(1360,900),(1024,768),(824,600)]:
            page.set_viewport_size({'width':size[0],'height':size[1]})
            nav('行为设置')
            for i,name in enumerate(BEHAVIOR_TABS):
                behavior_tab(page, name);shot(f'tuning-{i}',size)
            nav('场景试算');shot('scenario',size)
            nav('配置曲线');shot('curves-0',size)
            nav('曲线库');shot('curves-1',size)
            page.get_by_role('button',name='制作转译曲线',exact=True).click();shot('curve-compose',size)
            page.get_by_role('button',name='返回曲线库',exact=True).click()
            nav('配置管理');shot('profiles',size)
            page.get_by_role('button',name='新建配置',exact=True).click();shot('dialog-create',size);page.keyboard.press('Escape')
            nav('运行反馈')
            select=page.get_by_label('输入手柄',exact=True)
            old_device=select.input_value()
            if old_device!='test-controller':
                if not select.locator('option[value="test-controller"]').count():
                    page.get_by_role('button',name='刷新手柄列表',exact=True).click()
                    page.get_by_role('button',name='收起提示',exact=True).click()
                select.select_option('test-controller')
            shot('feedback',size)
            select.select_option(old_device)
            page.get_by_role('button',name='查看运行日志',exact=True).click();shot('dialog-logs',size);page.keyboard.press('Escape')
            nav('行为设置');behavior_tab(page, '目标规则')
            page.get_by_role('button',name='查看详情',exact=True).click()
            page.get_by_role('button',name='查看实际大小',exact=True).click();shot('dialog-observation',size);page.keyboard.press('Escape')
            nav('行为设置')
            behavior_tab(page, '控制响应')
            page.locator('.tuning-panel').filter(has=page.get_by_role('heading',name='定位抓取',exact=True)).get_by_role('button',name='说明：横向输出上限',exact=True).click();shot('popover-help',size);page.keyboard.press('Escape')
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
                for card in row['tuning']:
                    edges=card['numberRight']
                    assert not edges or max(edges)-min(edges)<1,card
                if row['name']=='tuning-1':
                    first, second, preview=row['tuning']
                    assert abs(first['y']-preview['y'])<1 and abs(first['x']-second['x'])<1,row['tuning']
                    demo=row['demo']
                    assert demo['diameter']/demo['width']>.45,demo
                    if row['size'][0]==1360:
                        assert demo['width']>=360,demo
                if row['name']=='tuning-2':
                    first, other, second, next_other, third=row['tuning']
                    for left,right in [(first,other),(second,next_other)]:
                        assert abs(left['y']-right['y'])<1 and abs(left['height']-right['height'])<1,row['tuning']
                    assert abs(first['x']-second['x'])<1 and abs(second['x']-third['x'])<1,row['tuning']
                    assert abs(other['x']-next_other['x'])<1,row['tuning']
                    assert second['y']-first['y']-first['height']>=16,row['tuning']
                if row['name']=='feedback':
                    d=row['device']
                    first,second=d['labels']
                    ends=[c['x']+c['width'] for c in (d['select'],d['index'])]
                    assert abs(first['x']-second['x'])<1 and abs(first['x']-row['alignment']['fields'])<1,d
                    assert abs(d['card']['x']+d['card']['width']-d['refresh']['x']-d['refresh']['width'])<1,d
                    assert abs(ends[0]-ends[1])<1,d
                    assert abs(d['select']['y']-d['refresh']['y'])<1 and abs(d['select']['height']-d['refresh']['height'])<1,d
                for controls in row['rows']:
                    if controls['label'].startswith(('播放移动','暂停移动')):
                        heights=[c['height'] for c in controls['controls']]
                        assert max(heights)-min(heights)<1,controls
        print(json.dumps({'states':len(rows),'overflows':[{'name':r['name'],'size':r['size'],'overflow':r['overflow']} for r in rows if r['overflow']],'page_errors':errors},ensure_ascii=False))
        browser.close()

if __name__=='__main__':main()
