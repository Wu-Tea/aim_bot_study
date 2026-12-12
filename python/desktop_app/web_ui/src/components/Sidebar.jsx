import React from "react";
import {
  SlidersHorizontal,
  ChartNoAxesCombined,
  ScanLine,
  Library,
  Activity,
  FolderKanban,
  Crosshair,
} from "lucide-react";
import { ThemeEditor } from "../theme-editor";

const NAV_GROUPS = [
  {
    label: "当前配置",
    items: [
      { id: "tuning", label: "行为设置", Icon: SlidersHorizontal },
      { id: "curves", label: "配置曲线", Icon: ChartNoAxesCombined },
      { id: "scenario", label: "场景试算", Icon: ScanLine },
    ],
  },
  {
    label: "资源库",
    items: [
      { id: "curveLibrary", label: "曲线库", Icon: Library },
      { id: "profiles", label: "配置管理", Icon: FolderKanban },
    ],
  },
  {
    label: "运行与诊断",
    items: [
      { id: "feedback", label: "运行反馈", Icon: Activity, showStatusDot: true },
    ],
  },
];

export function BrandHeader({ mouse }) {
  return (
    <div className="brand">
      <div className="brandmark" aria-hidden="true">
        <Crosshair />
      </div>
      <span className="brand-title">{mouse ? "鼠标助手" : "手柄助手"}</span>
    </div>
  );
}

export const Sidebar = React.memo(function Sidebar({
  navigation = NAV_GROUPS,
  page,
  boot,
  busy,
  onSwitchPage,
  appearance,
  themeSaving,
  onSaveTheme,
  statusPhase,
  hasActive,
}) {
  const dotClass =
    statusPhase === "failed"
      ? "nav-status-dot failed"
      : hasActive
        ? "nav-status-dot running"
        : "nav-status-dot";

  return (
    <aside className="sidebar">
      <nav className="nav" aria-label="主导航">
        {navigation.map((group) => (
          <div className="nav-group" key={group.label}>
            <span className="nav-group-label">{group.label}</span>
            {group.items.map(({ id, label, Icon, showStatusDot }) => (
              <button
                key={id}
                className={page === id ? "active" : ""}
                disabled={!boot || !!busy}
                aria-current={page === id ? "page" : undefined}
                title={label}
                aria-label={label}
                onClick={() => onSwitchPage(id)}
              >
                <Icon />
                <span>{label}</span>
                {showStatusDot && <i className={dotClass} aria-hidden="true" />}
              </button>
            ))}
          </div>
        ))}
      </nav>
      {boot && (
        <div className="nav sidebar-tools">
          <ThemeEditor
            appearance={appearance}
            saving={themeSaving}
            onSave={onSaveTheme}
          />
        </div>
      )}
    </aside>
  );
});
