"""Use the real desktop navigation in browser smoke checks."""

from playwright.sync_api import expect

PRIMARY_PAGES = ("曲线库", "行为设置", "场景试算", "运行反馈")
BEHAVIOR_TABS = ("画面感知", "目标规则", "控制响应", "动作联动")


def behavior_tab(page, label):
    tab = page.get_by_label("行为分类").get_by_role("button", name=label, exact=True)
    tab.click()
    expect(tab).to_have_attribute("aria-pressed", "true")


def open_page(page, label):
    menu_label = {"配置管理": "管理配置", "手柄绑定": "手柄绑定"}.get(label)
    if menu_label:
        page.get_by_role("button", name="当前配置设置", exact=True).click()
        page.get_by_role("menuitem", name=menu_label, exact=True).click()
        return
    nav = page.get_by_role("navigation", name="主导航")
    parent = "行为设置" if label == "响应曲线" else label
    nav.get_by_role("button", name=parent, exact=True).click()
    if label == "响应曲线":
        behavior_tab(page, "控制响应")
        page.get_by_role("button", name="响应曲线与标定", exact=True).click()
