import React from "react";
import { Dialog } from "radix-ui";
import { X } from "lucide-react";
import { IconButton, Select } from "../controls";
import { material } from "../materials";

const ProfileHistory = React.lazy(() => import("./ProfileHistory"));

const SUBMIT_LABELS = {
  create: "创建配置",
  copy: "创建副本",
  rename: "保存名称",
  import: "导入配置",
  reload: "放弃修改并重新载入",
  modelSelect: "载入模型设置",
  modelUnlink: "解除绑定",
  delete: "删除并保留备份",
  close: "丢弃草稿并关闭",
  raw: "校验并载入草稿",
  modelSync: "同步并继续",
  mouseStart: "确认启动鼠标",
  reset: "载入初始参数",
};

export function ModalHost({
  modal,
  setModal,
  busy,
  boot,
  onClose,
  onSubmit,
  onRefreshLogs,
  onRestoreHistory,
}) {
  const modelSpecChanges = modal?.changes
    ? Object.entries(modal.changes).filter(
        ([key]) => key !== "runtime.vision.model_path",
      )
    : [];

  return (
    <Dialog.Root
      open={!!modal}
      onOpenChange={(open) => {
        if (!open && !busy) onClose();
      }}
    >
      <Dialog.Portal>
        <Dialog.Overlay className="dialog-overlay" />
        <Dialog.Content
          {...material("overlay")}
          style={{ transformOrigin: modal?.origin }}
          data-anchored={modal?.origin ? "" : undefined}
          aria-describedby={
            modal?.description ? "desktop-dialog-description" : undefined
          }
          className={
            "dialog-content " +
            (["raw", "logs", "history"].includes(modal?.kind) ? "wide" : "")
          }
          onEscapeKeyDown={(e) => {
            e.preventDefault();
            onClose();
          }}
          onPointerDownOutside={(e) => e.preventDefault()}
        >
          <Dialog.Title>{modal?.title}</Dialog.Title>
          {modal?.description && (
            <Dialog.Description
              className="copyable"
              id="desktop-dialog-description"
            >
              {modal.description}
            </Dialog.Description>
          )}
          <IconButton
            label="关闭对话框"
            className="dialog-close"
            disabled={!!busy}
            onClick={onClose}
          >
            <X size={18} />
          </IconButton>

          <form
            onSubmit={(event) => {
              event.preventDefault();
              if (!modal?.confirmDiscard && modal?.kind !== "history") onSubmit();
            }}
          >
            <fieldset className="modal-fields" disabled={!!busy}>
              {modal?.kind === "history" && (
                <React.Suspense fallback={<p role="status">正在读取配置历史…</p>}>
                  <ProfileHistory key={modal.profileId} modal={modal} fields={boot.fields}
                    onClose={onClose} onRestore={onRestoreHistory} busy={busy} />
                </React.Suspense>
              )}
              {["create", "copy", "rename", "import"].includes(modal?.kind) && (
                <label className="stack">
                  名称
                  <input
                    autoFocus
                    required
                    maxLength="80"
                    value={modal.name ?? ""}
                    onChange={(e) =>
                      setModal({ ...modal, name: e.target.value })
                    }
                  />
                </label>
              )}

              {modal?.kind === "import" && modal.choices.length > 1 && (
                <label className="stack">
                  文件中的配置分支
                  <Select
                    value={modal.game}
                    onChange={(e) =>
                      setModal({ ...modal, game: e.target.value })
                    }
                  >
                    {modal.choices.map((c) => (
                      <option key={c} value={c}>
                        {c}
                      </option>
                    ))}
                  </Select>
                </label>
              )}

              {modelSpecChanges.length > 0 && (
                <dl className="changes">
                  {modelSpecChanges.map(([key, value]) => (
                    <div key={key}>
                      <dt>
                        {boot?.fields.find((f) => f.path === key)?.label ?? key}
                      </dt>
                      <dd>{String(value)}</dd>
                    </div>
                  ))}
                </dl>
              )}

              {modal?.kind === "raw" && (
                <textarea
                  className="code-editor"
                  aria-label="完整配置内容"
                  spellCheck="false"
                  value={modal.text}
                  onChange={(e) => setModal({ ...modal, text: e.target.value })}
                />
              )}

              {modal?.kind === "logs" && (
                <div style={{ marginTop: 12 }}>
                  <button
                    type="button"
                    disabled={!!busy}
                    onClick={onRefreshLogs}
                  >
                    刷新日志
                  </button>
                  {modal.stderr && (
                    <>
                      <h3>错误输出</h3>
                      <pre>{modal.stderr}</pre>
                    </>
                  )}
                  {modal.stdout && (
                    <>
                      <h3>运行输出</h3>
                      <pre>{modal.stdout}</pre>
                    </>
                  )}
                  {!modal.stderr && !modal.stdout && (
                    <p className="small muted">暂无日志</p>
                  )}
                </div>
              )}

              {modal?.error && (
                <p className="inline-error" role="alert">
                  {modal.error}
                </p>
              )}

              {modal?.confirmDiscard && (
                <div role="alert" style={{ marginTop: 14 }}>
                  <p>放弃这次配置编辑？</p>
                  <div className="actions">
                    <button type="button" onClick={() => setModal(null)}>
                      放弃修改并返回
                    </button>
                    <button
                      type="button"
                      className="primary"
                      onClick={() =>
                        setModal({ ...modal, confirmDiscard: false })
                      }
                    >
                      继续编辑
                    </button>
                  </div>
                </div>
              )}

              {!modal?.confirmDiscard && modal?.kind !== "history" && (
                <div className="actions">
                  <button
                    type="button"
                    disabled={!!busy}
                    onClick={onClose}
                  >
                    {modal?.kind === "logs" ? "关闭" : "取消"}
                  </button>
                  {modal?.kind !== "logs" && (
                    <button
                      type="submit"
                      className={
                        "primary " +
                        (modal?.kind === "delete" ? "danger-button" : "")
                      }
                      disabled={!!busy}
                    >
                      {busy ||
                        (modal?.kind === "restart"
                          ? modal?.confirmLabel
                          : SUBMIT_LABELS[modal?.kind] ?? "确定")}
                    </button>
                  )}
                </div>
              )}
            </fieldset>
          </form>
        </Dialog.Content>
      </Dialog.Portal>
    </Dialog.Root>
  );
}
