import React from "react";
import { Menu } from "../controls";
import { material } from "../materials";

const modelPath = (profile) => profile?.values["runtime.vision.model_path"] || "";
const modelName = (path) => path.split(/[\\/]/).at(-1);

export function ProfilesView({
  profiles,
  totalCount,
  selected,
  active,
  dirty,
  onSelectProfile,
  profileActions,
}) {
  if (!profiles.length) {
    return (
      <p className="empty">
        {totalCount ? "没有匹配的配置" : "暂无配置，点击右上角「新建配置」开始。"}
      </p>
    );
  }

  return (
    <div className="tablewrap" {...material("card")}>
      <table className="profiletable profile-list">
        <thead>
          <tr>
            <th>配置名称</th>
            <th>识别模型</th>
            <th>状态</th>
            <th>
              <span className="sr-only">操作</span>
            </th>
          </tr>
        </thead>
        <tbody>
          {profiles.map((p) => {
            const isRunning = active?.profile_id === p.id;
            const isDirty = dirty(p);
            const isSelected = selected === p.id;
            const path = modelPath(p);
            return (
              <tr key={p.id}>
                <td>
                  <div className="profile-row-name">
                    <button
                      type="button"
                      className="profile-row-select"
                      onClick={() => onSelectProfile(p.id)}
                    >
                      {p.name}
                    </button>
                    {isSelected && <span className="status-pill editing">当前编辑</span>}
                  </div>
                </td>
                <td title={path || undefined}>
                  {path ? (
                    <span className="copyable">{modelName(path)}</span>
                  ) : (
                    <span className="muted">未绑定</span>
                  )}
                </td>
                <td>
                  <div style={{ display: "inline-flex", gap: 6, flexWrap: "wrap" }}>
                    {isRunning && <span className="status-pill running">运行中</span>}
                    {isDirty && <span className="status-pill dirty">未保存</span>}
                    {!isRunning && !isDirty && <span className="muted">—</span>}
                  </div>
                </td>
                <td>
                  <Menu label={"管理配置：" + p.name} items={profileActions(p)} />
                </td>
              </tr>
            );
          })}
        </tbody>
      </table>
    </div>
  );
}
