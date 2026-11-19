"""Use the real desktop navigation in browser smoke checks."""

from playwright.sync_api import expect

PRIMARY_PAGES = ("曲线库", "配置曲线", "行为设置", "场景试算", "运行反馈")
BEHAVIOR_TABS = ("画面感知", "目标规则", "控制响应", "动作联动")


def behavior_tab(page, label):
    tab = page.get_by_label("行为分类").get_by_role("button", name=label, exact=True)
    tab.click()
    expect(tab).to_have_attribute("aria-pressed", "true")


def open_page(page, label):
    if label == "配置管理":
        page.get_by_role("button", name="更多设置", exact=True).click()
        page.get_by_role("menuitem", name="管理配置", exact=True).click()
        return
    nav = page.get_by_role("navigation", name="主导航")
    nav.get_by_role("button", name=label, exact=True).click()
