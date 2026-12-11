"""Real picker visuals and keyboard behavior against the isolated web service."""
import json
from playwright.sync_api import sync_playwright, expect
from desktop_test_navigation import behavior_tab, open_page
from project_paths import PROJECT_ROOT

OUT=PROJECT_ROOT/'output/playwright/select'
BRIDGE="""window.pywebview={api:{dispatch:async(command,payload={})=>{
 const r=await fetch('/rpc',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({command,payload})});return r.json();}}};"""

with sync_playwright() as p:
    OUT.mkdir(parents=True,exist_ok=True)
    browser=p.chromium.launch(channel='msedge',headless=True)
    page=browser.new_page(viewport={'width':1348,'height':928});page.add_init_script(BRIDGE)
    errors=[];page.on('pageerror',lambda e:errors.append(str(e)))
    page.goto('http://127.0.0.1:8877');expect(page.locator('.save-state')).to_have_text('已保存')
    assert page.evaluate("CSS.supports('appearance','base-select')")
    expect(page.locator('.app')).to_have_attribute('data-material','foundation')
    expect(page.locator('.tuning-panel').first).to_have_attribute('data-material','card')
    root=page.locator('html')
    expect(root).to_have_attribute('data-material-finish','frosted')
    assert page.evaluate("CSS.supports('position-anchor','--behavior-selection') && CSS.supports('transition-behavior','allow-discrete')")
    for label in ('控制响应', '画面感知', '目标规则', '动作联动'):
        page.get_by_role('button',name=label,exact=True).click()
    page.wait_for_function("""() => {
        const nav=document.querySelector('.sectionnav'), btn=nav?.querySelector(':scope > button.active');
        if (!btn || btn.textContent!=='动作联动') return false;
        const after=getComputedStyle(nav,'::after'), nr=nav.getBoundingClientRect(), br=btn.getBoundingClientRect();
        const dur=parseFloat(after.transitionDuration)||0;
        return after.content!=='none' && dur>0 && dur<=0.16 && getComputedStyle(btn).backgroundColor==='rgba(0, 0, 0, 0)'
            && Math.abs(parseFloat(after.left)-(br.left-nr.left-nav.clientLeft))<=2
            && Math.abs(parseFloat(after.width)-br.width)<=2
            && getComputedStyle(document.querySelector('.tuning-layout')).opacity==='1';
    }""")
    select=page.locator('[id="f-gamepad.auto_fire.fire_output"]')
    expect(select).to_have_css('appearance','base-select')
    select.click()
    assert select.evaluate("e=>e.matches(':open')")
    select.locator('option[value="RB"]').click();expect(select).to_have_value('RB')
    select.focus();page.keyboard.press('Space');page.keyboard.press('ArrowUp');page.keyboard.press('Enter')
    expect(select).to_have_value('RT')
    select.focus();page.keyboard.press('Space');page.keyboard.press('ArrowDown');page.keyboard.press('Escape')
    expect(select).to_have_value('RT');expect(select).to_be_focused()
    page.wait_for_function("""() => {
        const s=document.getElementById('f-gamepad.auto_fire.fire_output');
        return !s.matches(':open') && getComputedStyle(s,'::picker(select)').display==='none';
    }""")
    select.click()
    page.wait_for_function("""() => {
        const p=getComputedStyle(document.getElementById('f-gamepad.auto_fire.fire_output'),'::picker(select)');
        const dur=Math.max(...String(p.transitionDuration||'0s').split(',').map(v=>parseFloat(v)||0));
        return p.opacity==='1' && p.transitionBehavior.includes('allow-discrete') && dur>0 && dur<=0.16;
    }""")
    page.screenshot(path=str(OUT/'fire-open.png'))
    picker=select.evaluate("e=>{const s=getComputedStyle(e,'::picker(select)');return {background:s.backgroundColor,radius:s.borderRadius,maxHeight:s.maxHeight};}")
    assert picker['background']==page.locator(':root').evaluate("e=>{const probe=document.createElement('span');probe.style.background='var(--floating)';e.append(probe);const color=getComputedStyle(probe).backgroundColor;probe.remove();return color;}"),picker
    page.get_by_role('heading',name='行为设置',exact=True).click()
    assert not select.evaluate("e=>e.matches(':open')")
    expect(select).to_have_value('RT')
    open_page(page, '配置曲线')
    page.get_by_label('AI 响应曲线',exact=True).click()
    page.screenshot(path=str(OUT/'curve-open.png'))
    page.keyboard.press('Escape')
    page.get_by_role('button',name='曲线库',exact=True).click()
    rows=page.locator('.profiletable tbody tr')
    expect(rows.first).to_be_visible()
    entries=page.evaluate("async()=> (await window.pywebview.api.dispatch('curve_library')).data.entries")
    long_curve=next(entry['name'] for entry in entries if len(entry['points'])>=20)
    page.get_by_role('button',name=long_curve,exact=True).click()
    points=page.get_by_label('选择控制点',exact=True);points.click()
    assert len(points.locator('option').all())>=20
    assert float(points.evaluate("e=>getComputedStyle(e,'::picker(select)').height").replace('px',''))<=320
    page.screenshot(path=str(OUT/'points-open.png'));page.keyboard.press('Escape')
    open_page(page, '行为设置')
    behavior_tab(page, '目标规则')
    page.get_by_role('button',name='进入场景试算',exact=True).click()
    stage=page.get_by_label('抓取阶段',exact=True);stage.click()
    cdp=page.context.new_cdp_session(page)
    def set_transparency(value):
        cdp.send('Emulation.setEmulatedMedia', {'features': [{'name':'prefers-reduced-transparency','value':value}]})
        assert page.evaluate('(value)=>matchMedia(`(prefers-reduced-transparency: ${value})`).matches',value)
    def has_opaque_paper_background(card):
        return card.evaluate("""e => {
            const paper = document.createElement('span');
            paper.style.backgroundColor = 'var(--paper)';
            e.appendChild(paper);
            const expected = getComputedStyle(paper).backgroundColor;
            paper.remove();
            const ctx = document.createElement('canvas').getContext('2d');
            ctx.fillStyle = getComputedStyle(e).backgroundColor;
            ctx.fillRect(0, 0, 1, 1);
            return ctx.getImageData(0, 0, 1, 1).data[3] === 255 && getComputedStyle(e).backgroundColor === expected;
        }""")
    for value, expected_blur in [('no-preference','blur(12px)'), ('reduce','none')]:
        set_transparency(value)
        assert stage.evaluate("e=>getComputedStyle(e,'::picker(select)').backdropFilter")==expected_blur
    for finish in ['mottled','gradient']:
        page.evaluate('(finish)=>document.documentElement.dataset.materialFinish=finish',finish)
        for value, expected_blur in [('no-preference','blur(8px)'), ('reduce','none')]:
            set_transparency(value)
            assert stage.evaluate("e=>getComputedStyle(e,'::picker(select)').backdropFilter")==expected_blur
    page.evaluate("document.documentElement.dataset.materialFinish='frosted'")
    stage.locator('option[value="follow"]').click();expect(stage).to_have_value('follow')
    page.get_by_role('button',name='1:1 实际大小',exact=True).click()
    dialog=page.get_by_role('dialog',name='识别与采集大小')
    expect(dialog).to_have_attribute('data-material','overlay')
    assert dialog.evaluate("e=>getComputedStyle(e).backdropFilter")=='none'
    expect(dialog.get_by_role('combobox')).to_have_count(0)
    page.keyboard.press('Escape');expect(dialog).to_have_count(0)
    settings=page.get_by_role('button',name='更多设置',exact=True)
    settings.click()
    menu=page.get_by_role('menu')
    expect(menu).to_have_attribute('data-material','overlay')
    for value, expected_blur in [('no-preference','blur(12px)'), ('reduce','none')]:
        set_transparency(value)
        assert menu.evaluate("e=>getComputedStyle(e).backdropFilter")==expected_blur
    page.keyboard.press('Escape')
    set_transparency('no-preference')
    open_page(page, '行为设置')
    behavior_tab(page, '控制响应')
    theme_trigger=page.get_by_role('button',name='主题',exact=True)
    editor=page.get_by_role('dialog',name='主题设置')
    samples=editor.locator('.texture-choice input')
    custom_tab=editor.get_by_role('tab',name='自定义调色')
    def preset(key):
        return samples.and_(editor.locator(f'[value="{key}"]'))
    save=editor.get_by_role('button',name='保存主题',exact=True)
    def open_theme_editor():
        theme_trigger.click()
        expect(editor).to_be_visible()
        expect(theme_trigger).to_have_attribute('aria-expanded','true')
    def save_theme():
        save.click()
        expect(editor).to_have_count(0)
    open_theme_editor()
    expect(page.locator('.sidebar .theme-trigger')).to_be_visible()
    for width,height in [(1348,928),(824,600)]:
        page.set_viewport_size({'width':width,'height':height})
        page.wait_for_function("""()=>{const t=document.querySelector('.theme-trigger').getBoundingClientRect(),
            r=document.querySelector('.theme-editor').getBoundingClientRect();
            return t.top>innerHeight/2 && Math.abs(r.left-t.right-10)<2 && r.bottom<=innerHeight && r.bottom>=t.top-12
                && r.right<=innerWidth && r.top>=0;}""")
    page.set_viewport_size({'width':1348,'height':928})
    expect(preset('frosted')).to_be_checked()
    page.screenshot(path=str(OUT/'themes-open.png'))
    assert not page.evaluate("performance.getEntriesByType('resource').some(r => r.name.includes('/assets/texture-'))")
    expect(samples).to_have_count(23)
    foundation = page.locator('.app')
    def background():
        return foundation.evaluate('e => getComputedStyle(e).backgroundImage')
    palettes = set()
    for sample in samples.all():
        sample.locator('..').click()
        expect(sample).to_be_checked()
        key = sample.input_value()
        attribute = 'data-background-preset' if key.startswith('texture-') else 'data-material-finish'
        expect(root).to_have_attribute(attribute, key)
        image = background()
        assert 'gradient(' in image, key
        if key.startswith('texture-'):
            assert image not in palettes, key
            palettes.add(image)
    assert len(palettes) == 20
    surface = editor.get_by_label('表面纹理',exact=True)
    surfaces = set()
    for value in ('pure', 'frost', 'silk', 'brushed', 'weave', 'dots'):
        surface.select_option(value)
        expect(root).to_have_attribute('data-background-preset', 'texture-20')
        expect(root).to_have_attribute('data-surface-material', value)
        image = background()
        assert image not in surfaces, value
        surfaces.add(image)
    set_transparency('reduce')
    card = page.locator('.tuning-panel').first
    assert has_opaque_paper_background(card)
    set_transparency('no-preference')
    page.screenshot(path=str(OUT/'texture-gallery.png'))
    page.set_viewport_size({'width':824, 'height':600})
    expect(save).to_be_in_viewport()
    assert editor.evaluate('e => e.scrollWidth <= e.clientWidth')
    page.screenshot(path=str(OUT/'texture-gallery-narrow.png'))
    page.set_viewport_size({'width':1348, 'height':928})
    save_theme()
    page.reload()
    expect(root).to_have_attribute('data-background-preset', 'texture-20')
    open_theme_editor()
    expect(surface).to_have_value('dots')
    surface.select_option('weave')
    samples.last.press('ArrowLeft')
    expect(root).to_have_attribute('data-background-preset', 'texture-19')
    page.keyboard.press('Escape')
    expect(root).to_have_attribute('data-background-preset', 'texture-20')
    expect(root).to_have_attribute('data-surface-material', 'dots')
    def card_finish():
        return card.evaluate('e => {const s=getComputedStyle(e); return [s.backgroundImage,s.backdropFilter,s.backgroundColor]}')
    liquid = card_finish()
    assert 'frost-grain' not in liquid[0] and 'blur(' in liquid[1], liquid
    open_theme_editor()
    editor.get_by_role('radio', name='经典磨砂', exact=True).click()
    matte = card_finish()
    assert 'frost-grain' in matte[0] and matte[2] != liquid[2], matte
    editor.get_by_role('radio', name='轻结构', exact=True).click()
    airy = card_finish()
    assert airy[:2] == ['none', 'none'], airy
    page.keyboard.press('Escape')
    assert card_finish() == liquid
    expect(page.locator('.runtime-fps')).to_be_visible()
    open_theme_editor()
    editor.get_by_role('button',name='恢复默认',exact=True).click()
    save_theme()
    open_theme_editor()
    preset('mottled').locator('..').click()
    expect(root).to_have_attribute('data-material-finish','mottled')
    theme_trigger.click()
    expect(editor).to_have_count(0)
    expect(theme_trigger).to_have_attribute('aria-expanded','false')
    expect(root).to_have_attribute('data-material-finish','frosted')
    open_theme_editor()
    preset('mottled').locator('..').click()
    saved_commands = []
    def record_save(request):
        if request.method == 'POST' and request.url.endswith('/rpc'):
            command = request.post_data_json['command']
            if command in ('save', 'set_theme'):
                saved_commands.append(command)
    page.on('request', record_save)
    preset('mottled').press('Control+s')
    expect(editor).to_have_count(0)
    page.remove_listener('request', record_save)
    assert saved_commands == ['set_theme'], saved_commands
    page.reload()
    expect(page.locator('.save-state')).to_have_text('已保存')
    expect(root).to_have_attribute('data-material-finish','mottled')
    def reject_theme(route):
        if route.request.post_data_json.get('command') == 'set_theme':
            route.fulfill(json={'ok':False,'error':'只读测试'})
        else:
            route.continue_()
    page.route('**/rpc',reject_theme)
    open_theme_editor()
    expect(preset('mottled')).to_be_checked()
    preset('gradient').locator('..').click()
    save.click()
    expect(editor.get_by_role('alert')).to_contain_text('主题保存失败：只读测试')
    theme_trigger.click()
    expect(root).to_have_attribute('data-material-finish','mottled')
    page.unroute('**/rpc',reject_theme)
    open_theme_editor()
    preset('frosted').locator('..').click()
    save_theme()
    expect(root).to_have_attribute('data-material-finish','frosted')
    open_theme_editor()
    custom_tab.click()
    editor.get_by_label('主色调',exact=True).fill('#947AB8')
    expect(root).to_have_attribute('data-material-finish','custom')
    editor.get_by_label('辅色调',exact=True).fill('#12')
    expect(save).to_be_disabled()
    page.keyboard.press('Escape')
    expect(editor).to_have_count(0)
    expect(root).to_have_attribute('data-material-finish','frosted')
    expect(theme_trigger).to_be_focused()

    open_theme_editor()
    custom_tab.click()
    editor.get_by_label('主色调',exact=True).fill('#947AB8')
    editor.get_by_label('辅色调',exact=True).fill('#578A75')
    card=page.locator('.tuning-panel').first
    previous_surface=editor.evaluate('e=>getComputedStyle(e).backgroundColor')
    previous_card=card.evaluate('e=>getComputedStyle(e).backgroundColor')
    editor.get_by_label('材质透明度',exact=True).fill('34.5')
    assert editor.evaluate('e=>getComputedStyle(e).backgroundColor')!=previous_surface
    assert card.evaluate('e=>getComputedStyle(e).backgroundColor')!=previous_card
    editor.get_by_label('卡片高光',exact=True).fill('68')
    frosted_image=card.evaluate('e=>getComputedStyle(e).backgroundImage')
    editor.get_by_label('磨砂',exact=True).uncheck()
    smooth_blur=editor.evaluate("e=>parseFloat(getComputedStyle(e).backdropFilter.slice(5))")
    assert 0 < smooth_blur < 12
    set_transparency('reduce')
    assert editor.evaluate('e=>getComputedStyle(e).backdropFilter')=='none'
    assert has_opaque_paper_background(card)
    set_transparency('no-preference')
    smooth_image=card.evaluate('e=>getComputedStyle(e).backgroundImage')
    assert 'frost-grain' in frosted_image and 'frost-grain' not in smooth_image and 'radial-gradient(' in smooth_image
    pattern=editor.get_by_label('背景样式',exact=True)
    foundation=page.locator('.app')
    old_pattern=foundation.evaluate('e=>getComputedStyle(e).backgroundImage')
    editor.get_by_role('button',name='重新分布色块',exact=True).click()
    expect(editor).to_be_visible()
    assert foundation.evaluate('e=>getComputedStyle(e).backgroundImage')!=old_pattern
    pattern.select_option('linear')
    assert foundation.evaluate("e=>getComputedStyle(e).backgroundImage.startsWith('linear-gradient')")
    pattern.click()
    pattern.locator('option[value="multi"]').click()
    editor.get_by_label('底板颜色 3',exact=True).fill('#A3705D')
    assert foundation.evaluate("e=>getComputedStyle(e).backgroundImage.match(/radial-gradient/g).length") == 3
    page.screenshot(path=str(OUT/'theme-editor.png'))
    viewport=page.viewport_size
    page.set_viewport_size({'width':824,'height':600})
    assert editor.evaluate('e=>{const r=e.getBoundingClientRect();return r.right<=innerWidth&&r.bottom<=innerHeight&&e.scrollWidth<=e.clientWidth;}')
    page.set_viewport_size(viewport)
    save_theme()
    page.reload()
    expect(page.locator('.save-state')).to_have_text('已保存')
    expect(root).to_have_attribute('data-material-finish','custom')
    open_theme_editor()
    expect(custom_tab).to_have_attribute('aria-selected','true')
    expect(editor.get_by_label('主色调',exact=True)).to_have_value('#947AB8')
    expect(editor.get_by_label('材质透明度',exact=True)).to_have_value('34.5')
    expect(editor.get_by_label('卡片高光',exact=True)).to_have_value('68')
    expect(editor.get_by_label('磨砂',exact=True)).not_to_be_checked()
    expect(pattern).to_have_value('multi')
    expect(editor.get_by_label('底板颜色 3',exact=True)).to_have_value('#A3705D')
    editor.get_by_role('button',name='恢复默认',exact=True).click()
    expect(root).to_have_attribute('data-material-finish','frosted')
    editor.get_by_role('button',name='取消',exact=True).click()
    expect(root).to_have_attribute('data-material-finish','custom')
    open_theme_editor()
    editor.get_by_role('button',name='恢复默认',exact=True).click()
    save_theme()
    open_theme_editor()
    expect(preset('frosted')).to_be_checked()
    custom_tab.click()
    expect(editor.get_by_label('主色调',exact=True)).to_have_value('#6F98C2')
    page.keyboard.press('Escape')
    page.emulate_media(reduced_motion='reduce')
    page.get_by_role('button',name='动作联动',exact=True).click()
    assert page.evaluate("""() => {
        const nav=document.querySelector('.sectionnav'), btn=nav.querySelector(':scope > button.active');
        const after=getComputedStyle(nav,'::after'), nr=nav.getBoundingClientRect(), br=btn.getBoundingClientRect();
        return parseFloat(after.transitionDuration)===0 && Math.abs(parseFloat(after.left)-(br.left-nr.left-nav.clientLeft))<=2;
    }""")
    select.click()
    assert select.evaluate("e=>e.matches(':open') && parseFloat(getComputedStyle(e,'::picker(select)').transitionDuration)===0")
    page.keyboard.press('Escape')
    assert select.evaluate("e=>!e.matches(':open') && getComputedStyle(e,'::picker(select)').display==='none'")
    page.emulate_media(reduced_motion='no-preference',forced_colors='active')
    assert page.evaluate("getComputedStyle(document.querySelector('.sectionnav'),'::after').content")=='none'
    assert select.evaluate('e=>getComputedStyle(e).appearance')=='auto'
    assert not errors,errors
    print(json.dumps({'passed':True,'picker':picker,'keyboard':True,'escape_and_outside':True,'long_list':True,'dialog':True,'theme_persistence':True,'custom_theme':True,'forced_colors':True,'page_errors':errors}))
    browser.close()
