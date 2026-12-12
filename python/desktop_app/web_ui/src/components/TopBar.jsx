import React from "react";
import { Box, LoaderCircle, Play, Save, Square } from "lucide-react";
import { Menu, Select } from "../controls";
import { launchModes } from "../feedback";
import { WindowControls } from "../window-controls";

export function TopBar({
  boot,
  busy,
  draft,
  drafts,
  selected,
  catalogState,
  dirty,
  menuItems,
  visionEnabled,
  mouse,
  selectedModel,
  showingModel,
  active,
  owned,
  mode,
  plan,
  processing,
  primaryLabel,
  primaryAction,
  canApply,
  onSelectProfile,
  onChangeLaunchMode,
  onOpenModelPicker,
  onStop,
  onWindowError,
}) {
  const PrimaryIcon = processing
    ? LoaderCircle
    : primaryLabel?.includes("保存") || canApply
      ? Save
      : Play;

  return (
    <header className="topbar">
      <div className="profile-top">
        <div className="profile-pill">
          <label className="profile-caption" htmlFor="editing-profile">
            配置
          </label>
          <Select
            id="editing-profile"
            className="profile-select"
            aria-label="当前配置"
            value={selected ?? ""}
            disabled={!!busy || !boot || !!catalogState}
            onChange={(e) => onSelectProfile(e.target.value)}
          >
            {!draft && <option value="">尚无配置</option>}
            {Object.values(drafts).map((p) => (
              <option key={p.id} value={p.id}>
                {p.name}
                {selected !== p.id && dirty(p) ? "（未保存）" : ""}
              </option>
            ))}
          </Select>
        </div>
        <span
          className={"save-state " + (dirty(draft) ? "dirty" : "sr-only")}
          role="status"
        >
          {draft ? (dirty(draft) ? "未保存" : "已保存") : "尚无配置"}
        </span>
        {boot && <Menu label="更多设置" disabled={!!busy} items={menuItems} />}
      </div>

      <div className="top-actions">
        {draft && !mouse && (
          <Select
            id="launch-mode"
            aria-label="启动模式"
            value={visionEnabled ? "vision" : "gamepad"}
            disabled={processing}
            onChange={(event) =>
              onChangeLaunchMode(event.target.value === "vision")
            }
          >
            <option value="vision">{launchModes.vision}</option>
            <option value="gamepad">{launchModes.gamepad}</option>
          </Select>
        )}

        {draft && visionEnabled && !selectedModel && !showingModel && (
          <button
            className="model-missing-btn"
            disabled={!!busy}
            title="设置识别模型"
            onClick={onOpenModelPicker}
          >
            <Box size={15} />
            <span>设置识别模型</span>
          </button>
        )}

        {active && (
          <button
            className="stop-action"
            title="停止配置"
            disabled={!!busy}
            onClick={onStop}
          >
            <Square size={13} />
            <span>停止配置</span>
          </button>
        )}

        {primaryLabel && (
          <button
            className="primary"
            title={owned && mode === "invalid" ? plan?.error : undefined}
            disabled={processing || !primaryAction}
            aria-busy={processing}
            onClick={primaryAction}
          >
            <PrimaryIcon
              className={processing ? "busy-spinner" : undefined}
              size={15}
            />
            <span>{busy ? "正在处理…" : primaryLabel}</span>
          </button>
        )}

        <WindowControls active={!!active} onError={onWindowError} />
      </div>
    </header>
  );
}
