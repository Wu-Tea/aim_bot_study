import React, { useState, useEffect, useRef, useMemo, useCallback } from "react";
import { createRoot } from "react-dom/client";
import { Dialog } from "radix-ui";
import {
  SlidersHorizontal,
  ChartSpline,
  Library,
  Gamepad2,
  Activity,
  X,
  Plus,
  FolderOpen,
  Play,
  Square,
  Save,
  LoaderCircle,
  ArrowLeft,
  RefreshCw,
  ChevronRight,
} from "lucide-react";
import { IconButton, Menu, Select } from "./controls";
import { Field, Group, isFieldValid } from "./fields";
import { FieldHelp } from './field-help';
import { Preview } from "./preview";
import { CurveWorkspace } from "./curve-workspace";
import { Feedback } from "./feedback";
import { WindowControls } from "./window-controls";
import { copy, eq, rpc, phases } from "./bridge";
import "./surfaces.css";
import "./app.css";
import "./solid-glass.css";
const titles = {
  tuning: "参数调校",
  curves: "响应曲线",
  profiles: "配置管理",
  devices: "模型与设备",
  feedback: "运行反馈",
};
const tuningGroups = {
  acquire: ["首次瞄准"],
  follow: ["持续跟随"],
  assist: ["辅助输入", "手动介入"],
  target: ["目标与识别", "人物震动提醒"],
  fire: ["开火与压枪"],
  preview: [],
};
function App() {
  const [boot, setBoot] = useState(null),
    [drafts, setDrafts] = useState({}),
    [saved, setSaved] = useState({}),
    [selected, setSelected] = useState(null),
    [page, setPage] = useState("tuning"),
    [tab, setTab] = useState("acquire");
  const [previewMode, setPreviewMode] = useState("acquire");
  const [deviceTab, setDeviceTab] = useState("capture");
  const [returnView, setReturnView] = useState(null);
  const returnScroll = useRef(null);
  const [curveWorkspaceStates, setCurveWorkspaceStates] = useState({});
  const curveSaveRef = useRef(null);
  const onCurveWorkspaceState = useCallback((id, state) => {
    setCurveWorkspaceStates((previous) => previous[id]?.pending === state.pending && previous[id]?.inLibrary === state.inLibrary ? previous : { ...previous, [id]: state });
  }, []);
  const [focusField, setFocusField] = useState(null);
  const [restartFor, setRestartFor] = useState(null);
  const [application, setApplication] = useState(null);
  const [busy, setBusy] = useState(""),
    [notice, setNotice] = useState(null),
    [modal, setModal] = useState(null),
    [status, setStatus] = useState({ phase: "stopped" }),
    [devices, setDevices] = useState([]),
    [reload, setReload] = useState(null),
    [connection, setConnection] = useState(null);
  const pendingRef = useRef(false),
    statusEpoch = useRef(0),
    viewport = useRef(null);
  const draft = drafts[selected];
  const captureNote = status.capture?.message === '已关闭' ? '' : status.capture?.message;
  const requestModalClose = () => {
    if (busy) return;
    if (modal?.confirmDiscard) { setModal({ ...modal, confirmDiscard: false }); return; }
    if (modal?.kind === 'raw' && modal.text !== modal.initialText)
      setModal({ ...modal, confirmDiscard: true });
    else setModal(null);
  };
  const enterPage = (destination) => {
    if (destination !== page) {
      setReturnView((parent) => ({ page, tab, deviceTab, previewMode, scroll: viewport.current?.scrollTop || 0, parent }));
      setPage(destination);
    }
  };
  const goBack = () => {
    if (!returnView) return;
    returnScroll.current = returnView.scroll;
    setPage(returnView.page); setTab(returnView.tab); setDeviceTab(returnView.deviceTab);
    setPreviewMode(returnView.previewMode);
    setReturnView(returnView.parent);
  };
  const dirtyById = useMemo(() => Object.fromEntries(
    Object.values(drafts).map((p) => [p.id,
      !eq(
        { values: p.values, curve: p.curve, config: p.config },
        { values: saved[p.id]?.values, curve: saved[p.id]?.curve, config: saved[p.id]?.config },
      ),
    ]),
  ), [drafts, saved]);
  const dirty = (p) => !!p && dirtyById[p.id];
  // A primitive snapshot keeps unrelated edits out of preview rendering/RPC.
  const geometryValuesJson = useMemo(() => draft && boot ? JSON.stringify(
    Object.fromEntries(boot.geometry_fields.map((path) => [path, draft.values[path]])),
  ) : null, [draft?.values, boot]);
  const changePreviewMode = useCallback((mode) => {
    setPreviewMode(mode);
    if (tab === "acquire" || tab === "follow") setTab(mode);
  }, [tab]);
  const anyDirty = Object.values(dirtyById).some(Boolean) || Object.values(curveWorkspaceStates).some((state) => state.pending),
    active = status.record,
    owned = !!(
      draft &&
      active &&
      (active.profile_id === draft.id ||
        String(active.config_path)
          .replaceAll("\\", "/")
          .endsWith("/" + draft.id + ".toml"))
    );
  const unsavedNames = [
    ...Object.values(drafts).filter((p) => dirtyById[p.id]).map((p) => `配置“${p.name}”`),
    ...Object.entries(curveWorkspaceStates).filter(([, state]) => state.pending).map(([id]) => `“${drafts[id]?.name || '当前配置'}”的曲线草稿`),
  ].join('、');
  const transitioning =
    owned && ["starting", "stopping"].includes(status.phase);
  // Saved bindings survive reopening the desktop; process-local reload state does not.
  const curveBindingKnown = !!(active?.curve_binding && saved[selected]?.curve_binding);
  const needsRestart = owned && (restartFor === active.process_id ||
    (curveBindingKnown && JSON.stringify(active.curve_binding) !== JSON.stringify(saved[selected].curve_binding)));
  const appliedState = owned && application?.processId === active.process_id ? application.state : null;
  const setDraft = (d) => setDrafts((prev) => ({ ...prev, [d.id]: d }));
  const curveWorkspaceCache = useRef({});
  const remember = (d) => {
    setSaved((prev) => ({ ...prev, [d.id]: copy(d) }));
    setDraft(d);
  };
  const run = async (label, work) => {
    if (pendingRef.current) return;
    pendingRef.current = true;
    setBusy(label);
    setNotice(null);
    setModal((current) => current?.error ? { ...current, error: null } : current);
    try {
      const result = await work();
      if (typeof result === "string") setNotice({ text: result });
      return result;
    } catch (e) {
      if (modal) setModal((current) => current ? { ...current, error: e.message } : current);
      else setNotice({ error: true, text: e.message, field: e.field });
      throw e;
    } finally {
      pendingRef.current = false;
      setBusy("");
    }
  };
  const safely = (label, work) => run(label, work).catch(() => {});
  useEffect(() => {
    let alive = true;
    const load = () =>
      rpc("bootstrap")
        .then((data) => {
          if (!alive) return;
          setBoot(data);
          const items = Object.fromEntries(data.profiles.map((p) => [p.id, p]));
          setDrafts(copy(items));
          setSaved(copy(items));
          setSelected(
            items[data.selected]
              ? data.selected
              : (data.profiles[0]?.id ?? null),
          );
          setConnection("");
          if (!data.profiles.length) setPage("profiles");
          if (data.errors.length)
            setNotice({
              error: true,
              text:
                "部分配置未能读取，原文件已保留：\n" + data.errors.join("\n"),
            });
        })
        .catch((e) => {
          if (alive) setConnection(e.message);
        });
    if (window.pywebview?.api) load();
    else window.addEventListener("pywebviewready", load, { once: true });
    return () => {
      alive = false;
      window.removeEventListener("pywebviewready", load);
    };
  }, []);
  useEffect(() => {
    if (!boot) return;
    let alive = true,
      timer;
    const poll = async () => {
      const epoch = statusEpoch.current;
      try {
        const s = await rpc("status");
        if (alive && epoch === statusEpoch.current)
          setStatus((previous) => eq(previous, s) ? previous : s);
      } catch (e) {
        if (alive && epoch === statusEpoch.current)
          setNotice({ error: true, text: "运行状态读取失败：" + e.message });
      }
      if (alive) timer = setTimeout(poll, 1000);
    };
    poll();
    return () => {
      alive = false;
      clearTimeout(timer);
    };
  }, [boot]);
  useEffect(() => {
    if (!reload || !status.control) return;
    const state = status.control;
    if (state.request_id === reload.request_id && state.status !== 1) {
      setReload(null);
      if (state.status === 3) setRestartFor(status.record?.process_id);
      if (state.status === 2) setRestartFor(null);
      setApplication({ processId: status.record?.process_id, state: state.status === 2 ? 'applied' : 'failed' });
      if (state.status !== 2) {
        setNotice({ error: true, text: "配置已保存，需要重启才能全部生效。" });
      }
    }
  }, [status.control, reload]);
  useEffect(() => {
    window.requestDesktopClose = () => {
      if (pendingRef.current) {
        setNotice({ text: "请等待当前操作完成后关闭。" });
        return;
      }
      if (modal) { requestModalClose(); return; }
      if (anyDirty)
        setModal({
          kind: "close",
          title: "关闭工作空间",
          description:
            `未保存：${unsavedNames}。关闭会丢弃这些修改，正在运行的程序会继续运行。`,
        });
      else
        rpc("window_close").catch((e) =>
          setNotice({ error: true, text: e.message }),
        );
    };
    return () => delete window.requestDesktopClose;
  }, [anyDirty, modal, unsavedNames]);
  useEffect(() => {
    viewport.current?.scrollTo(0, returnScroll.current ?? 0);
    returnScroll.current = null;
  }, [page]);
  useEffect(() => {
    if (!focusField || busy) return;
    const input = document.getElementById(focusField.id);
    if (input) {
      let disclosure = input.closest("details");
      while (disclosure) {
        disclosure.open = true;
        disclosure = disclosure.parentElement?.closest("details");
      }
      input.focus({ preventScroll: true });
      input.scrollIntoView({ block: "center", behavior: "auto" });
    }
    setFocusField(null);
  }, [focusField, busy, page, tab, deviceTab, selected]);
  const valuesUpdate = (changes) =>
    setDraft({ ...draft, values: { ...draft.values, ...changes } });
  const setValue = (path, value) => {
    valuesUpdate({ [path]: value });
    if (notice?.field?.profileId === selected && notice.field.path === path &&
        isFieldValid(boot.fields.find((field) => field.path === path), value)) setNotice(null);
  };
  const applyResult = (result) => {
    if (result.status) {
      ++statusEpoch.current;
      setStatus(result.status);
      if (result.status.record) setApplication({ processId: result.status.record.process_id, state: 'applied' });
    }
    if (result.profile) remember(result.profile);
    if (result.error) {
      if (result.profile && owned) setApplication({ processId: active.process_id, state: 'failed' });
      setNotice({ error: true, text: result.error });
    }
    else if (result.reload) {
      const r = result.reload;
      setApplication({ processId: active?.process_id, state: r.status === 2 ? 'applied' : r.status === 1 ? 'pending' : 'failed' });
      setReload(r.status === 1 ? r : null);
      if (r.status === 3) setRestartFor(active?.process_id);
      if (r.status === 2) setRestartFor(null);
      if (![1, 2].includes(r.status)) {
        setNotice({ error: true, text: "已保存，需要重启：" + r.message });
      }
    } else if (result.message) {
      if (result.profile && owned && !result.status) setApplication({ processId: active.process_id, state: 'pending' });
      if (!result.profile) setNotice({ text: result.message });
    }
  };
  const proposal = (candidate = draft, { revealError = true } = {}) => {
    const invalid = boot.fields.find((field) =>
      !field.readonly && (!isFieldValid(field, candidate.values[field.path]) ||
        (field.path === 'gamepad.output_transfer.outer_deadzone' &&
          candidate.values['gamepad.output_transfer.deadzone'] + candidate.values[field.path] >= 1)),
    );
    if (!invalid) return candidate;
    if (revealError) {
      setSelected(candidate.id);
      const section = Object.entries(tuningGroups).find(([, names]) => names.includes(invalid.group));
      if (invalid.group === '响应标定' || invalid.group === '响应曲线') {
        enterPage('curves');
      } else if (section) {
        enterPage("tuning");
        setTab(section[0]);
        if (["acquire", "follow"].includes(section[0])) setPreviewMode(section[0]);
      } else {
        enterPage("devices");
        setDeviceTab(invalid.group === "捕获与模型" ? "capture" : "input");
      }
      setFocusField({ id: "f-" + invalid.path });
    }
    const error = Error(invalid.path === 'gamepad.output_transfer.outer_deadzone' &&
      candidate.values['gamepad.output_transfer.deadzone'] + candidate.values[invalid.path] >= 1
      ? '起点与终点死区之和须小于 100%。'
      : `请检查「${invalid.label}」，当前值无效。`);
    error.field = { profileId: candidate.id, path: invalid.path };
    throw error;
  };
  const save = (apply = true) =>
    safely("正在校验并保存…", async () =>
      applyResult(await rpc("save", { ...proposal(), apply })),
    );
  const start = (candidate = draft, confirmed_runtime = null) =>
    safely("正在校验模型与配置…", async () => {
      const result = await rpc("start", {
        ...proposal(candidate),
        confirmed_runtime,
      });
      if (result.needs_model_sync) {
        setModal({
          kind: "modelSync",
          title: "同步模型规格",
          description:
            "模型实际输入与当前设置不同。确认后更新草稿，再继续启动。",
          changes: result.needs_model_sync,
          candidate,
          confirmed_runtime,
        });
        return;
      }
      if (result.needs_restart) {
        setModal({
          kind: "restart",
          title: owned ? "重启当前配置" : "切换运行配置",
          description:
            "将先保存并校验当前草稿，正常停止运行中的程序，再启动此配置。",
          identity: result.needs_restart,
          candidate,
        });
        return;
      }
      applyResult(result);
      if (!result.error) setRestartFor(null);
    });
  const primary = () => {
    if (needsRestart) start();
    else if (owned) save();
    else if (!draft?.values["runtime.vision.model_path"]) {
      enterPage("devices");
      setDeviceTab("capture");
      chooseModel();
    } else start();
  };
  useEffect(() => {
    const key = (e) => {
      if ((e.ctrlKey || e.metaKey) && e.key === "s") {
        e.preventDefault();
        if (draft && !modal && !busy) {
          if (page === 'curves' && curveSaveRef.current) curveSaveRef.current();
          else save();
        }
      }
    };
    document.addEventListener("keydown", key);
    return () => document.removeEventListener("keydown", key);
  }, [draft, modal, busy, page, tab, deviceTab, previewMode]);
  useEffect(() => {
    if (selected && boot)
      rpc("select", { id: selected }).catch((e) =>
        setNotice({ error: true, text: e.message }),
      );
  }, [selected, boot]);
  const chooseModel = () =>
    safely("正在选择并读取模型…", async () => {
      const config = copy(draft.config);
      config.runtime = {
        ...config.runtime,
        vision: {
          ...config.runtime?.vision,
          ...Object.fromEntries(
            Object.entries(draft.values)
              .filter(([key]) => key.startsWith("runtime.vision."))
              .map(([key, value]) => [key.slice(15), value]),
          ),
        },
      };
      const result = await rpc("model", { config });
      if (result)
        setModal({
          kind: "modelSelect",
          title: "使用识别模型",
          description: result.path,
          changes: {
            "runtime.vision.model_path": result.path,
            ...result.changes,
          },
          candidate: draft,
        });
    });
  const chooseImport = () =>
    safely("正在读取配置文件…", async () => {
      const result = await rpc("import_choose");
      if (result)
        setModal({
          kind: "import",
          title: "导入独立配置",
          ...result,
          game: result.choices[0],
        });
    });
  const submitModal = async (e) => {
    e?.preventDefault();
    if (!modal || busy) return;
    const m = modal;
    const target = m.profileId ? drafts[m.profileId] : draft;
    await safely("正在处理…", async () => {
      if (m.kind === "create" || m.kind === "copy") {
        const p = await rpc(
          m.kind,
          m.kind === "create"
            ? { name: m.name }
            : { ...proposal(target, { revealError: false }), name: m.name },
        );
        remember(p);
        setSelected(p.id);
        enterPage("devices");
        setDeviceTab("capture");
        setNotice({ text: `${m.kind === 'create' ? '已创建配置' : '已创建副本'}“${p.name}”` });
      } else if (m.kind === "rename") {
        const p = await rpc("rename", { ...target, name: m.name });
        setSaved((prev) => ({ ...prev, [p.id]: p }));
        setDraft({ ...target, name: p.name, revision: p.revision });
        setNotice({ text: `已重命名为“${p.name}”` });
      } else if (m.kind === "delete") {
        const archive = await rpc("delete", target);
        setDrafts((prev) => {
          const next = { ...prev };
          delete next[target.id];
          return next;
        });
        setSaved((prev) => {
          const next = { ...prev };
          delete next[target.id];
          return next;
        });
        delete curveWorkspaceCache.current[target.id];
        setCurveWorkspaceStates((previous) => { const next = { ...previous }; delete next[target.id]; return next; });
        if (selected === target.id) setSelected(Object.keys(drafts).find((id) => id !== target.id) ?? null);
        setNotice({ text: "已移至可恢复备份：" + archive });
      } else if (m.kind === "import") {
        const p = await rpc("import", {
          token: m.token,
          name: m.name,
          game: m.game,
        });
        remember(p);
        setSelected(p.id);
        enterPage("devices");
        setDeviceTab("capture");
        setNotice({ text: `已导入配置“${p.name}”` });
      } else if (m.kind === "raw") {
        const p = await rpc("raw_apply", { ...draft, text: m.text });
        setDraft(p);
        setNotice({ text: "完整配置已校验并载入草稿，尚未保存。" });
      } else if (m.kind === "close") await rpc("window_close");
      else if (m.kind === "reload") {
        remember(await rpc("reload", { id: draft.id }));
        setNotice({ text: '已重新载入保存的配置，未保存的配置修改已放弃。' });
      } else if (m.kind === "reset") {
        setDraft(await rpc("reset", draft));
        setNotice({ text: '初始参数已载入草稿，保存后生效。' });
      } else if (m.kind === "modelSelect") {
        setDraft({
          ...m.candidate,
          values: { ...m.candidate.values, ...m.changes },
        });
        setNotice({ text: "模型与输入规格已载入草稿，保存后生效。" });
      }
      setModal(null);
    });
  };
  const modalAction = () => {
    if (modal.kind === "modelSync") {
      const candidate = {
        ...modal.candidate,
        values: { ...modal.candidate.values, ...modal.changes },
      };
      setDraft(candidate);
      setModal(null);
      start(candidate, modal.confirmed_runtime);
    } else if (modal.kind === "restart") {
      const m = modal;
      setModal(null);
      start(m.candidate, m.identity);
    } else submitModal();
  };
  const groups = useMemo(() => boot ? Object.groupBy(boot.fields, (f) => f.group) : {}, [boot]);
  const namedModal = (kind, title, profile = draft) =>
    setModal({
      kind,
      title,
      profileId: profile?.id,
      name:
        kind === "rename"
          ? profile.name
          : kind === "copy"
            ? profile.name + " 副本"
            : "",
    });
  const logs = () =>
    safely("正在读取运行日志…", async () =>
      setModal({ kind: "logs", title: "运行日志", ...(await rpc("logs")) }),
    );
  const profileActions = (profile) => [
    { label: "重命名…", action: () => namedModal("rename", "重命名配置", profile) },
    { label: "复制配置…", action: () => namedModal("copy", "复制配置", profile) },
    {
      label: "导出配置…",
      action: () => safely("正在导出配置…", async () => {
        const path = await rpc("export_profile", proposal(profile));
        return path ? "已导出到 " + path : undefined;
      }),
    },
    null,
    {
      label: "删除配置…",
      danger: true,
      disabled: active?.profile_id === profile.id,
      action: () => setModal({
        kind: "delete",
        title: `删除「${profile.name}」？`,
        profileId: profile.id,
        description: "已保存的配置会移入备份。未保存的修改会丢失。",
      }),
    },
  ];
  const menuItems = draft
    ? [
        ...(owned ? [{ label: "仅保存配置", action: () => save(false) }] : []),
        ...(owned ? [{
          label: "重启当前配置…",
          action: () => start(),
          disabled: transitioning || !draft.values["runtime.vision.model_path"],
        }] : []),
        {
          label: "编辑完整配置…",
          action: () =>
            safely("正在生成配置草稿…", async () => {
              const text = await rpc("raw", proposal());
              setModal({
                kind: "raw",
                title: "完整配置（当前草稿）",
                text, initialText: text,
              });
            }),
        },
        null,
        {
          label: "重新载入已保存内容…",
          action: () =>
            setModal({
              kind: "reload",
              title: "重新载入配置",
              description: "会丢弃此配置的未保存草稿，并读取磁盘上的最新版本。",
            }),
        },
        {
          label: "恢复初始参数…",
          action: () =>
            setModal({
              kind: "reset",
              title: "恢复初始参数",
              description:
                "将创建或导入时的参数和曲线载入草稿。保存后才影响配置文件。",
            }),
        },
      ]
    : [];
  return (
    <>
      <div className="app">
        <aside className="sidebar">
          <div className="brand">
            <div className="brandmark">
              <Gamepad2 size={23} />
            </div>
            <span>手柄助手</span>
          </div>
          <nav className="nav" aria-label="主导航">
            {[
              [SlidersHorizontal, "tuning"],
              [ChartSpline, "curves"],
              [Library, "profiles"],
              [Gamepad2, "devices"],
              [Activity, "feedback"],
            ].map(([Icon, id]) => (
              <button
                key={id}
                className={page === id ? "active" : ""}
                disabled={!!busy}
                aria-current={page === id ? "page" : undefined}
                title={titles[id]}
                aria-label={titles[id]}
                onClick={() => { setReturnView(null); setPage(id); }}
              >
                <Icon />
                <span>{titles[id]}</span>
              </button>
            ))}
          </nav>
        </aside>
        <div className="shell">
          <header className="topbar">
            <div className="profile-top">
                <Select
                  className="profile-select"
                  aria-label="当前配置"
                  value={selected ?? ""}
                  disabled={!!busy || !boot}
                  onChange={(e) => {
                    setReturnView(null);
                    setSelected(e.target.value);
                  }}
                >
                  {!draft && <option value="">尚无配置</option>}
                  {Object.values(drafts).map((p) => (
                    <option key={p.id} value={p.id}>
                      {p.name}
                      {selected !== p.id && dirty(p) ? "（未保存）" : ""}
                    </option>
                  ))}
                </Select>
                <span className={"save-state " + (dirty(draft) ? "dirty" : "sr-only")} role="status">
                  {draft ? (dirty(draft) ? "未保存" : "已保存") : "尚无配置"}
                </span>
            </div>
            <div className="top-actions">
              <span className="run-state" role="status" title={active && drafts[active.profile_id]
                ? `运行配置：${drafts[active.profile_id].name}` : undefined}>
                <i className={"dot " + (active ? "" : "off")} />
                {active && !owned && status.phase === "running" ? "其他配置运行中" :
                  owned && status.initialized ? needsRestart ? "运行中 · 待重启" : reload ? "运行中 · 等待应用" :
                    appliedState === 'failed' ? '运行中 · 应用失败' : appliedState === 'pending' ? '运行中 · 待应用' :
                      appliedState === 'applied' ? '运行中 · 已应用' : curveBindingKnown ? "运行中" : "运行中 · 设置待确认" : phases[status.phase]}
              </span>
              {draft && !owned && dirty(draft) && (
                <button title="保存配置（Ctrl+S）" aria-label="保存配置" className="quiet" disabled={!!busy} onClick={() => save(false)}>
                  <Save size={16} />
                  保存配置
                </button>
              )}
              {active && <button
                title="停止"
                disabled={!!busy}
                onClick={() => safely("正在请求退出…", () => rpc("stop"))}
              >
                <Square size={13} />
                停止
              </button>}
              <button
                className="primary"
                disabled={!draft || !!busy || transitioning}
                aria-busy={!!busy || transitioning}
                title={owned ? '保存并应用（Ctrl+S）' : undefined}
                onClick={primary}
              >
                {busy || transitioning ? (
                  <LoaderCircle className="busy-spinner" size={15} />
                ) : owned ? (
                  <Save size={15} />
                ) : (
                  <Play size={15} />
                )}{" "}
                {busy
                  ? busy === "正在校验模型与配置…"
                    ? "正在检查…"
                    : "正在处理…"
                  : transitioning
                    ? phases[status.phase]
                    : owned
                      ? needsRestart
                        ? "保存并重启"
                        : appliedState === 'failed' ? '重试应用' : "保存并应用"
                      : active
                        ? "切换并启动"
                        : !draft?.values["runtime.vision.model_path"]
                          ? "选择模型"
                          : "启动配置"}
              </button>
              {draft && <Menu label="当前配置设置" disabled={!!busy} items={menuItems} />}
            </div>
            <WindowControls active={!!active} onError={(text) => setNotice({error: true, text})} />
          </header>
          {notice && (
            <div
              className={"notice " + (notice.error ? "error" : "")}
              role={notice.error ? "alert" : "status"}
            >
              <span>{notice.text}</span>
              <IconButton label="收起提示" onClick={() => setNotice(null)}>
                <X size={16} />
              </IconButton>
            </div>
          )}
          {status.phase === "failed" && (
            <div className="runtime-failure" role="alert">
              <span>
                运行失败：
                {status.error?.split("\n").filter(Boolean).at(-1) ||
                  "请查看日志"}
              </span>
              <button onClick={logs}>查看日志</button>
            </div>
          )}
          <main className="viewport">
            <div className="workspace">
              {!boot ? (
                <div className="empty">
                  <h1>{connection || '正在连接桌面…'}</h1>
                  {connection && <button onClick={() => location.reload()}>重试连接</button>}
                </div>
              ) : (
                <>
                  <div className="heading">
                    <div className="heading-title">
                      {returnView && <button disabled={!!busy} onClick={goBack}><ArrowLeft size={16} />返回{titles[returnView.page]}</button>}
                      <h1>{titles[page]}</h1>
                    </div>
                    {page === "profiles" && (
                      <div className="heading-actions">
                        <button className="quiet" onClick={chooseImport} disabled={!!busy}>
                          <FolderOpen size={16} />导入配置
                        </button>
                        <button
                          className="primary"
                          disabled={!!busy}
                          onClick={() => namedModal("create", "新建配置")}
                        >
                          <Plus size={16} />
                          新建配置
                        </button>
                      </div>
                    )}
                  </div>
                  <fieldset
                    ref={viewport}
                    className="workspace-fields"
                    disabled={!!busy}
                  >
                    {page === "profiles" ? (
                      <>
                        {Object.keys(drafts).length ? <div className="tablewrap">
                          <table className="profiletable profile-list">
                            <thead>
                              <tr>
                                <th>配置名称</th>
                                <th>曲线</th>
                                <th>状态</th>
                                <th><span className="sr-only">操作</span></th>
                              </tr>
                            </thead>
                            <tbody>
                              {Object.values(drafts).map((p) => (
                                <tr
                                  key={p.id}
                                  className={
                                    selected === p.id ? "selected-row" : ""
                                  }
                                >
                                  <td>
                                    <button className="quiet table-name" aria-label={"编辑配置：" + p.name} onClick={() => {
                                      setSelected(p.id);
                                      enterPage("tuning");
                                    }}>{p.name}</button>
                                  </td>
                                  <td>
                                    {
                                      {
                                        linear: "线性",
                                        cod_dynamic_legacy_lut: "动态",
                                        custom_lut: "自定义",
                                      }[p.curve.algorithm]
                                    }
                                  </td>
                                  <td>
                                    {[active?.profile_id === p.id && '运行中', dirty(p) && '未保存',
                                      !p.values['runtime.vision.model_path'] && '待选模型'].filter(Boolean).join(' · ') || '—'}
                                  </td>
                                  <td>
                                    <Menu label={'管理配置：' + p.name} items={profileActions(p)} />
                                  </td>
                                </tr>
                              ))}
                            </tbody>
                          </table>
                        </div> : <p className="empty">新建或导入一份配置。</p>}
                      </>
                    ) : page === "feedback" ? (
                      <Feedback status={status} logs={logs} run={safely} />
                    ) : !draft ? (
                      <div className="empty">
                        <h2>暂无配置</h2>
                        <button onClick={() => setPage("profiles")}>
                          前往配置管理
                        </button>
                      </div>
                    ) : page === "tuning" ? (
                      <>
                        <div
                          className="sectionnav"
                          role="group"
                          aria-label="调校分类"
                        >
                          {[
                            ["acquire", "首次瞄准"],
                            ["follow", "持续跟随"],
                            ["assist", "输入与手动"],
                            ["target", "目标与识别"],
                            ["fire", "开火与压枪"],
                            ["preview", "效果与决策"],
                          ].map(([id, label]) => (
                            <button
                              key={id}
                              className={tab === id ? "active" : ""}
                              aria-pressed={tab === id}
                              onClick={() => {
                                setTab(id);
                                if (id === "acquire" || id === "follow")
                                  setPreviewMode(id);
                              }}
                            >
                              {label}
                            </button>
                          ))}
                        </div>
                        <div
                          className={
                            "split tuning-layout " +
                            (["assist", "fire"].includes(tab)
                              ? "without-preview"
                              : tab === "preview" ? "preview-detail" : "")
                          }
                        >
                          <div key={tab}>
                            {(() => {
                              const names = tuningGroups[tab];
                              return names.map((name) =>
                                ["手动介入"].includes(
                                  name,
                                ) ? (
                                  <Group
                                    key={name}
                                    name={name}
                                    fields={groups[name] ?? []}
                                    draft={draft}
                                    setValue={setValue}
                                    fold
                                  />
                                ) : (
                                  <React.Fragment key={name}>
                                    {(groups[name] ?? []).some(
                                      (f) => !f.advanced,
                                    ) && (
                                      <Group
                                        name={name}
                                        hideHeading={["首次瞄准", "持续跟随", "目标与识别", "开火与压枪"].includes(name)}
                                        fields={groups[name].filter(
                                          (f) => !f.advanced,
                                        )}
                                        draft={draft}
                                        setValue={setValue}
                                        fold={
                                          name === "手动介入"
                                        }
                                      />
                                    )}
                                    {groups[name]?.some((f) => f.advanced) && (
                                      <Group
                                        name={name + "高级参数"}
                                        fields={groups[name].filter(
                                          (f) => f.advanced,
                                        )}
                                        draft={draft}
                                        setValue={setValue}
                                        fold
                                      />
                                    )}
                                  </React.Fragment>
                                ),
                              );
                            })()}
                          </div>
                          <div hidden={["assist", "fire"].includes(tab)}>
                            <Preview
                              key={selected}
                              valuesJson={geometryValuesJson}
                              disabled={!!busy}
                              mode={previewMode}
                              active={!["assist", "fire"].includes(tab)}
                              showModeSwitch={tab === "target"}
                              setMode={changePreviewMode}
                              detailed={tab === "preview"}
                              onOpenDetails={() => setTab("preview")}
                              onEditParameters={() => setTab(previewMode)}
                            />
                          </div>
                        </div>
                      </>
                    ) : page === "curves" ? (
                      <CurveWorkspace key={selected} draft={draft} seeds={boot.seeds}
                        cache={curveWorkspaceCache.current[selected] ??= {}}
                        saveRef={curveSaveRef} onStateChange={onCurveWorkspaceState}
                        fields={boot.fields.filter((f) => f.group === '响应标定')}
                        setValue={setValue} run={safely}
                        onApply={(curve, changes) => {
                          setDraft({ ...draft, curve, values: { ...draft.values, ...changes } });
                        }} />
                    ) : page === "devices" ? (
                      <>
                        <div
                          className="sectionnav"
                          role="group"
                          aria-label="设备分类"
                        >
                          {[
                            ["capture", "模型与采集"],
                            ["input", "手柄与诊断"],
                          ].map(([key, label]) => (
                            <button
                              key={key}
                              className={deviceTab === key ? "active" : ""}
                              aria-pressed={deviceTab === key}
                              onClick={() => setDeviceTab(key)}
                            >
                              {label}
                            </button>
                          ))}
                        </div>
                        <section
                          className="section model-section"
                          hidden={deviceTab !== "capture"}
                        >
                          <div className="model-file">
                            <div className="model-name">
                              <div className="field-label">
                                <h2>识别模型</h2>
                                <FieldHelp field={boot.fields.find(f => f.path === 'runtime.vision.model_path')} value={draft.values['runtime.vision.model_path']} />
                              </div>
                              <strong title={draft.values['runtime.vision.model_path']}>
                                {draft.values["runtime.vision.model_path"]
                                  ?.split(/[\\/]/)
                                  .at(-1) || "尚未选择模型"}
                              </strong>
                              {draft.values['runtime.vision.model_path'] && <p className="small muted">
                                输入尺寸 {draft.values['runtime.vision.tensor_width']} × {draft.values['runtime.vision.tensor_height']} px
                              </p>}
                            </div>
                            <button onClick={chooseModel}>{draft.values['runtime.vision.model_path'] ? '更换模型…' : '选择模型…'}</button>
                          </div>
                        </section>
                        <div className={"device-grid device-tab-" + deviceTab}>
                          <section>
                            <h2>采集设置</h2>
                            {(groups["捕获与模型"] ?? [])
                              .filter(
                                (f) =>
                                  ![
                                    "runtime.vision.model_path",
                                    "runtime.vision.tensor_width",
                                    "runtime.vision.tensor_height",
                                  ].includes(f.path),
                              )
                              .map((f) => (
                                <Field
                                  key={f.path}
                                  field={f}
                                  value={draft.values[f.path]}
                                  onChange={(v) => setValue(f.path, v)}
                                />
                              ))}
                          </section>
                          <section>
                            <div className="row field-row device-select-row">
                              <div className="field-label">
                                <label htmlFor="input-device">输入手柄</label>
                                <FieldHelp field={boot.fields.find(f => f.path === 'runtime.input.device_id')} value={draft.values['runtime.input.device_id']} />
                              </div>
                              <div className="rowcontrol">
                                <Select
                                  id="input-device"
                                  value={
                                    draft.values["runtime.input.auto_detect"]
                                      ? "auto"
                                      : draft.values["runtime.input.device_id"]
                                  }
                                  onChange={(e) => {
                                    const d = devices.find(
                                      (x) => x.id === e.target.value,
                                    );
                                    valuesUpdate({
                                      "runtime.input.auto_detect":
                                        e.target.value === "auto",
                                      "runtime.input.device_id": d?.id ?? "",
                                      "runtime.input.device_name": d?.name ?? "",
                                    });
                                  }}
                                >
                                  <option value="auto">自动选择</option>
                                  {!draft.values["runtime.input.auto_detect"] &&
                                    !devices.some(
                                      (d) =>
                                        d.id ===
                                        draft.values["runtime.input.device_id"],
                                    ) && (
                                      <option
                                        value={
                                          draft.values["runtime.input.device_id"]
                                        }
                                      >
                                        {draft.values[
                                          "runtime.input.device_name"
                                        ] || "已保存的手柄（未检测到）"}
                                      </option>
                                    )}
                                  {devices.map((d) => (
                                    <option key={d.id} value={d.id}>
                                      {d.name}
                                    </option>
                                  ))}
                                </Select>
                                <IconButton className="icon-button quiet" label="刷新手柄列表" onClick={() =>
                                  safely('正在查找手柄…', async () => {
                                    const list = await rpc('devices');
                                    setDevices(list);
                                    return list.length ? `找到 ${list.length} 个手柄` : '未找到手柄，请检查连接。';
                                  })}>
                                  <RefreshCw size={16} />
                                </IconButton>
                              </div>
                            </div>
                            {(groups["输入设备"] ?? [])
                              .filter(
                                (f) =>
                                  f.path === "runtime.input.controller_index",
                              )
                              .map((f) => (
                                <Field
                                  key={f.path}
                                  field={f}
                                  value={draft.values[f.path]}
                                  onChange={(v) => setValue(f.path, v)}
                                />
                              ))}
                            <details className="disclosure device-diagnostics">
                              <summary>
                                <span className="disclosure-name">诊断记录</span>
                                {captureNote && <span className="small muted capture-summary">{captureNote}</span>}
                                <ChevronRight className="disclosure-chevron" size={18} />
                              </summary>
                              <div className="inside">
                                <div className="row field-row">
                                  <div className="field-label">
                                    <label htmlFor="performance-capture">性能采集</label>
                                    <FieldHelp field={{ label: '性能采集', help: '记录每帧耗时、GPU 占用和游戏帧时间，最多 12 小时。开关立即生效，结束后保留日志。' }} />
                                  </div>
                                  <input
                                    id="performance-capture"
                                    type="checkbox"
                                    className="switch"
                                    checked={!!status.capture?.enabled}
                                    disabled={!!active || !status.capture}
                                    aria-describedby={active || captureNote ? 'performance-capture-state' : undefined}
                                    onChange={(event) => {
                                      const enabled = event.target.checked;
                                      safely(enabled ? "正在开启性能采集…" : "正在关闭性能采集…", async () => {
                                        const result = await rpc("capture", { enabled });
                                        ++statusEpoch.current;
                                        setStatus(result.status);
                                        return result.message;
                                      });
                                    }}
                                  />
                                </div>
                                {(active || captureNote) &&
                                  <p className="note capture-status" id="performance-capture-state" role="status">
                                    {[captureNote, active && '停止助手后可更改。'].filter(Boolean).join(' ')}
                                  </p>}
                                {(groups["诊断记录"] ?? []).map((f) => (
                                  <Field
                                    key={f.path}
                                    field={f}
                                    value={draft.values[f.path]}
                                    onChange={(v) => setValue(f.path, v)}
                                  />
                                ))}
                              </div>
                            </details>
                          </section>
                        </div>
                      </>
                    ) : null}
                  </fieldset>
                </>
              )}
            </div>
          </main>
        </div>
      </div>
      <Dialog.Root
        open={!!modal}
        onOpenChange={(open) => {
          if (!open && !busy) requestModalClose();
        }}
      >
        <Dialog.Portal>
          <Dialog.Overlay className="dialog-overlay" />
          <Dialog.Content
              aria-describedby={modal?.description || modal?.kind === "raw" ? "desktop-dialog-description" : undefined}
            className={
              "dialog-content " +
              (["raw", "logs"].includes(modal?.kind) ? "wide" : "")
            }
            onEscapeKeyDown={(e) => {
              e.preventDefault();
              requestModalClose();
            }}
            onPointerDownOutside={(e) => e.preventDefault()}
          >
            <Dialog.Title>{modal?.title}</Dialog.Title>
            {(modal?.description || modal?.kind === "raw") && <Dialog.Description id="desktop-dialog-description">
              {modal.description || "校验通过后载入草稿。"}
            </Dialog.Description>}
            <IconButton
              label="关闭对话框"
              className="dialog-close"
              disabled={!!busy}
              onClick={requestModalClose}
            >
              <X size={18} />
            </IconButton>
            <form onSubmit={(event) => { event.preventDefault(); if (!modal?.confirmDiscard) modalAction(); }}>
              <fieldset className="modal-fields" disabled={!!busy}>
                {["create", "copy", "rename", "import"].includes(
                  modal?.kind,
                ) && (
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
                {modal?.kind === "import" && (
                  <label className="stack">
                    文件中的配置分支
                    <Select
                      value={modal.game}
                      onChange={(e) =>
                        setModal({ ...modal, game: e.target.value })
                      }
                    >
                      {modal.choices.map((c) => (
                        <option key={c}>{c}</option>
                      ))}
                    </Select>
                  </label>
                )}
                {modal?.changes && (
                  <dl className="changes">
                    {Object.entries(modal.changes).map(([key, value]) => (
                      <div key={key}>
                        <dt>
                          {boot?.fields.find((f) => f.path === key)?.label ??
                            key}
                        </dt>
                        <dd>{String(value)}</dd>
                      </div>
                    ))}
                  </dl>
                )}
                {modal?.kind === "raw" && (
                  <textarea
                    className="code-editor"
                    spellCheck="false"
                    value={modal.text}
                    onChange={(e) =>
                      setModal({ ...modal, text: e.target.value })
                    }
                  />
                )}
                {modal?.kind === "logs" && (
                  <>
                    <button type="button" disabled={!!busy} onClick={logs}>
                      刷新日志
                    </button>
                    {modal.stderr && <><h3>错误输出</h3><pre>{modal.stderr}</pre></>}
                    {modal.stdout && <><h3>运行输出</h3><pre>{modal.stdout}</pre></>}
                    {!modal.stderr && !modal.stdout && <p className="small muted">暂无日志</p>}
                  </>
                )}
                {modal?.error && (
                  <p className="inline-error" role="alert">
                    {modal.error}
                  </p>
                )}
                {modal?.confirmDiscard && <div role="alert"><p>放弃完整配置中的未应用修改？</p><div className="actions"><button type="button" onClick={() => setModal(null)}>放弃修改并返回</button><button type="button" onClick={() => setModal({ ...modal, confirmDiscard: false })}>继续编辑</button></div></div>}
                {!modal?.confirmDiscard && <div className="actions">
                  <button
                    type="button"
                    disabled={!!busy}
                    onClick={requestModalClose}
                  >
                    {modal?.kind === "logs"
                      ? "关闭"
                      : "取消"}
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
                        ({
                          create: '创建配置',
                          copy: '创建副本',
                          rename: '保存名称',
                          import: '导入配置',
                          reload: '放弃修改并重新载入',
                          modelSelect: '载入模型设置',
                          delete: "删除并保留备份",
                          close: "丢弃草稿并关闭",
                          raw: "校验并载入草稿",
                          modelSync: "同步并继续",
                          restart: "保存并重启",
                          reset: "载入初始参数",
                        }[modal?.kind] ??
                          "确定")}
                    </button>
                  )}
                </div>}
              </fieldset>
            </form>
          </Dialog.Content>
        </Dialog.Portal>
      </Dialog.Root>
    </>
  );
}
createRoot(document.getElementById("root")).render(<App />);
