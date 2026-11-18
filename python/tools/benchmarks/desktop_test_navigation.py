"""Use the real desktop navigation in browser smoke checks."""

PRIMARY_PAGES = ("配置库", "行为设置", "场景试算", "运行反馈")
BEHAVIOR_TABS = ("画面感知", "目标规则", "控制响应", "动作联动")


def behavior_tab(page, label):
    page.get_by_label("行为分类").get_by_role("button", name=label, exact=True).click()


def open_page(page, label):
    nav = page.get_by_role("navigation", name="主导航")
    parent = {"响应曲线": "行为设置", "手柄绑定": "配置库"}.get(label, label)
    nav.get_by_role("button", name=parent, exact=True).click()
    if label == "响应曲线":
        behavior_tab(page, "控制响应")
        page.get_by_role("button", name="响应曲线与标定", exact=True).click()
    elif label == "手柄绑定":
        page.get_by_role("button", name="手柄绑定", exact=True).click()
