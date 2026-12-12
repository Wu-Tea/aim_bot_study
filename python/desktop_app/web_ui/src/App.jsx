import React, {
  lazy,
  Suspense,
  useState,
  useEffect,
  useLayoutEffect,
  useRef,
  useMemo,
  useCallback,
} from "react";
import {
  X,
  Plus,
  FolderOpen,
  ArrowLeft,
  RefreshCw,
  Search,
  ChevronRight,
} from "lucide-react";
import { IconButton, Menu, Select } from "./controls";
import { Field, isFieldValid } from "./fields";
import { useMouseDevices } from "./mouse/discovery";
import { BehaviorFields, behaviorSectionFor, behaviorTabs } from "./behavior-fields";
import { FieldHelp } from "./field-help";
import { expandScene } from "./scene-motion";
import { Feedback, RuntimeStrip } from "./feedback";
import { copy, eq, rpc, phases } from "./bridge";
import {
  bindMaterialRenderer,
  DEFAULT_THEME,
  material,
  publishMaterialTheme,
} from "./materials";
import { BrandHeader, Sidebar } from "./components/Sidebar";
import { TopBar } from "./components/TopBar";
import { ProfilesView } from "./components/ProfilesView";
import { ModalHost } from "./components/ModalHost";

const CurveWorkspace = lazy(() =>
  import("./curve-workspace").then((module) => ({ default: module.CurveWorkspace })),
);

const TITLES = {
  tuning: "行为设置",
  mouse: "鼠标控制",
  perception: "画面感知",
  curves: "配置曲线",
  curveLibrary: "曲线库",
  profiles: "配置管理",
  scenario: "场景试算",
  feedback: "运行反馈",
};

const modelPath = (profile) => profile?.values["runtime.vision.model_path"] || "";
const modelName = (path) => path.split(/[\\/]/).at(-1);

function dialogOrigin(event) {
  const rect = event?.target?.closest('button, [role="menuitem"]')?.getBoundingClientRect();
  if (rect) {
    return `calc(50% + ${rect.left + rect.width / 2}px - 50vw) calc(50% + ${rect.top + rect.height / 2}px - 50vh)`;
  }
}

export function App({ mouseUI, Preview }) {
  const home = mouseUI ? "mouse" : "tuning";
  const [boot, setBoot] = useState(null);
  const [drafts, setDrafts] = useState({});
  const [saved, setSaved] = useState({});
  const [selected, setSelected] = useState(null);
  const [page, setPage] = useState(home);
  const [mouseSection, setMouseSection] = useState("input");
  const [tab, setTab] = useState("target");
  const [previewMode, setPreviewMode] = useState("acquire");
  const [appearance, setAppearance] = useState({ theme: DEFAULT_THEME, custom_theme: null });
  const [themeSaving, setThemeSaving] = useState(false);
  const [catalogState, setCatalogState] = useState(null);
  const [profileQuery, setProfileQuery] = useState(null);

  const searchTrigger = useRef(null);
  const searchInput = useRef(null);
  const searchOpen = profileQuery !== null;
  useLayoutEffect(() => {
    if (page === "profiles" && searchOpen) searchInput.current?.focus();
    if (page !== "profiles" && searchOpen) setProfileQuery(null);
  }, [page, searchOpen]);

  const [returnView, setReturnView] = useState(null);
  const returnScroll = useRef(null);
  const workspace = useRef(null);
  const tuningLayout = useRef(null);
  const sceneSource = useRef(null);
  const lastView = useRef({ page, tab });
  const selectionInitialized = useRef(false);
  const [curveDraftPending, setCurveDraftPending] = useState(false);
  const curveSaveRef = useRef(null);
  const [focusField, setFocusField] = useState(null);
  const [plan, setPlan] = useState(null);
  const [application, setApplication] = useState(null);
  const [busy, setBusy] = useState("");
  const [notice, setNotice] = useState(null);
  const [modal, setModal] = useState(null);
  const [status, setStatus] = useState({});
  const [statusError, setStatusError] = useState("");
  const [devices, setDevices] = useState([]);
  const [reload, setReload] = useState(null);
  const [connection, setConnection] = useState(null);

  const pendingRef = useRef(false);
  const statusEpoch = useRef(0);
  const viewport = useRef(null);
  const curveWorkspaceCache = useRef({});

  const draft = drafts[selected];
  const selectedModel = modelPath(draft);
  const visionEnabled = draft?.values["runtime.vision.enabled"] !== false;
  const canLaunch = !!draft && (!visionEnabled || !!selectedModel);

  const profileMatches =
    page === "profiles"
      ? Object.values(drafts).filter((profile) =>
          profile.name
            .toLocaleLowerCase()
            .includes((profileQuery || "").trim().toLocaleLowerCase()),
        )
      : [];

  const captureNote = status.capture?.message === "已关闭" ? "" : status.capture?.message;

  const requestModalClose = () => {
    if (busy) return;
    if (modal?.confirmDiscard) {
      setModal({ ...modal, confirmDiscard: false });
      return;
    }
    if (modal?.kind === "raw" && modal.text !== modal.initialText) {
      setModal({ ...modal, confirmDiscard: true });
    } else {
      setModal(null);
    }
  };

  const enterPage = useCallback(
    (destination, behaviorSection, fieldId) => {
      if (destination === page && (!behaviorSection || behaviorSection === tab)) {
        if (fieldId) setFocusField({ id: fieldId });
        return;
      }
      const scroll = viewport.current?.scrollTop || 0;
      setReturnView((parent) => ({ page, tab, scroll, parent }));
      setPage(destination);
      if (behaviorSection) setTab(behaviorSection);
      if (fieldId) setFocusField({ id: fieldId });
    },
    [page, tab],
  );

  const openScenario = useCallback(() => {
    sceneSource.current = workspace.current
      ?.querySelector(".preview-surface")
      ?.getBoundingClientRect();
    enterPage("scenario");
  }, [enterPage]);

  const switchPage = useCallback((id) => {
    setReturnView(null);
    setPage(id);
  }, []);

  const goBack = () => {
    if (!returnView) return;
    if (page === "scenario" && returnView.page === "tuning" && returnView.tab === "target") {
      sceneSource.current = workspace.current
        ?.querySelector(".observation-surface")
        ?.getBoundingClientRect();
    }
    returnScroll.current = returnView.scroll;
    setPage(returnView.page);
    if (returnView.page === "tuning") setTab(returnView.tab);
    setReturnView(returnView.parent);
  };

  const dirtyById = useMemo(
    () =>
      Object.fromEntries(
        Object.values(drafts).map((p) => {
          const previous = saved[p.id];
          return [
            p.id,
            p !== previous &&
              ((p.values !== previous?.values && !eq(p.values, previous?.values)) ||
                (p.curve !== previous?.curve && !eq(p.curve, previous?.curve)) ||
                (p.config !== previous?.config && !eq(p.config, previous?.config))),
          ];
        }),
      ),
    [drafts, saved],
  );
  const dirty = (p) => !!p && dirtyById[p.id];

  const geometryValuesJson = useMemo(
    () =>
      !mouseUI && draft && boot
        ? JSON.stringify(
            Object.fromEntries(boot.geometry_fields.map((path) => [path, draft.values[path]])),
          )
        : null,
    [draft?.values, boot],
  );

  const editBehavior = (section, fieldId) => mouseUI
    ? enterPage("perception", null, fieldId)
    : enterPage("tuning", section, fieldId);
  const editStageResponse = () => {
    editBehavior(
      "control",
      previewMode === "acquire"
        ? "f-gamepad.ads.output_limit_x"
        : "f-gamepad.bodylock.output_limit_x",
    );
  };

  const anyDirty = Object.values(dirtyById).some(Boolean) || curveDraftPending;
  const active = status.record;
  const runningMouse = active?.input_mode === "mouse";
  const mousePage = page === "mouse";
  const otherEdition = !!active && runningMouse !== !!mouseUI;
  const discovery = useMouseDevices(!!mouseUI && !!draft && !active);
  const owned = !!(
    !otherEdition &&
    draft &&
    active &&
    (active.profile_id === draft.id ||
      String(active.config_path)
        .replaceAll("\\", "/")
        .endsWith("/" + draft.id + ".toml"))
  );

  const unsavedNames = [
    ...Object.values(drafts)
      .filter((p) => dirtyById[p.id])
      .map((p) => `配置“${p.name}”`),
    ...(curveDraftPending ? ["曲线库草稿"] : []),
  ].join("、");

  const transitioning = owned && ["starting", "stopping"].includes(status.phase);
  const instance = owned ? active.process_id + "/" + active.process_created : null;
  const receipt = status.control;
  const receiptKey = [
    receipt?.request_id,
    receipt?.revision,
    receipt?.status,
    status.control_error,
  ].join("/");

  useEffect(() => {
    if (!instance || transitioning) return;
    let current = true;
    const timer = setTimeout(async () => {
      try {
        const mode = await rpc("application_plan", draft);
        if (current) setPlan({ draft, instance, receiptKey, mode });
      } catch (error) {
        if (current) setPlan({ draft, instance, receiptKey, mode: "invalid", error: error.message });
      }
    }, 80);
    return () => {
      current = false;
      clearTimeout(timer);
    };
  }, [draft, instance, transitioning, receiptKey]);

  const mode =
    plan && plan.draft === draft && plan.instance === instance && plan.receiptKey === receiptKey
      ? plan.mode
      : "checking";
  const needsRestart =
    owned && (mode === "restart" || (mode === "apply" && !!status.control_error));
  const canApply = owned && mode === "apply" && !needsRestart;
  const appliedState =
    owned && application?.processId === active.process_id ? application.state : null;

  const setDraft = (d) => setDrafts((prev) => ({ ...prev, [d.id]: d }));
  const remember = (d) => {
    setSaved((prev) => ({ ...prev, [d.id]: d }));
    setDraft(d);
  };

  const run = async (label, work) => {
    if (pendingRef.current) return;
    pendingRef.current = true;
    setBusy(label);
    setNotice(null);
    setModal((current) => (current?.error ? { ...current, error: null } : current));
    try {
      const result = await work();
      if (typeof result === "string") setNotice({ text: result });
      return result;
    } catch (e) {
      if (modal && !["mouseStart", "modelSync", "restart"].includes(modal.kind))
        setModal((current) => (current ? { ...current, error: e.message } : current));
      else setNotice({ error: true, text: e.message, field: e.field });
      throw e;
    } finally {
      pendingRef.current = false;
      setBusy("");
    }
  };
  const safely = (label, work) => run(label, work).catch(() => {});

  const saveTheme = useCallback(async (theme, customTheme) => {
    setThemeSaving(true);
    try {
      const savedTheme = await rpc("set_theme", { theme, custom_theme: customTheme });
      publishMaterialTheme(savedTheme.theme, savedTheme.custom_theme);
      setAppearance(savedTheme);
    } finally {
      setThemeSaving(false);
    }
  }, []);

  // Bootstrap
  useEffect(() => {
    let alive = true;
    const load = () =>
      rpc("bootstrap", { selected_only: true })
        .then((data) => {
          if (!alive) return;
          const savedAppearance = {
            theme: data.theme ?? DEFAULT_THEME,
            custom_theme: data.custom_theme ?? null,
          };
          publishMaterialTheme(savedAppearance.theme, savedAppearance.custom_theme);
          setAppearance(savedAppearance);
          setBoot(data);
          if (data.profiles_pending) setCatalogState("loading");
          const items = Object.fromEntries(data.profiles.map((p) => [p.id, p]));
          setDrafts(items);
          setSaved(items);
          setSelected(items[data.selected] ? data.selected : (data.profiles[0]?.id ?? null));
          setConnection("");
          if (!data.profiles.length) setPage("profiles");
          if (data.errors.length || data.upgrade_warning) {
            setNotice({
              error: true,
              text: [
                data.upgrade_warning,
                data.errors.length &&
                  "部分配置未能读取，原文件已保留：\n" + data.errors.join("\n"),
              ]
                .filter(Boolean)
                .join("\n"),
            });
          }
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

  useLayoutEffect(() => bindMaterialRenderer(document.documentElement), []);
  useLayoutEffect(() => {
    if (boot || connection) document.getElementById("startup-screen")?.remove();
  }, [boot, connection]);

  // Background profile catalog hydration
  useEffect(() => {
    if (catalogState !== "loading") return;
    let alive = true;
    const load = async () => {
      try {
        const data = await rpc("profile_catalog", { selected: boot.selected });
        if (!alive) return;
        const catalog = Object.fromEntries(data.profiles.map((profile) => [profile.id, profile]));
        const mergeCatalog = (current) => {
          const merged = { ...catalog, ...current };
          const order = new Set([...data.order, ...Object.keys(merged)]);
          return Object.fromEntries(
            [...order].filter((id) => merged[id]).map((id) => [id, merged[id]]),
          );
        };
        setDrafts(mergeCatalog);
        setSaved(mergeCatalog);
        setCatalogState(null);
        if (data.errors.length) {
          setNotice({
            error: true,
            text: "部分配置未能读取，原文件已保留：\n" + data.errors.join("\n"),
          });
        }
      } catch (error) {
        if (!alive) return;
        setCatalogState({ error: error.message });
      }
    };
    let frame = requestAnimationFrame(() => {
      frame = requestAnimationFrame(load);
    });
    return () => {
      alive = false;
      cancelAnimationFrame(frame);
    };
  }, [boot, catalogState]);

  // Status polling
  useEffect(() => {
    if (!boot) return;
    let alive = true;
    let timer;
    const poll = async () => {
      const epoch = statusEpoch.current;
      try {
        const s = await rpc("status");
        if (alive && epoch === statusEpoch.current) {
          setStatus((previous) => (eq(previous, s) ? previous : s));
          setStatusError("");
        }
      } catch (e) {
        if (alive && epoch === statusEpoch.current) setStatusError(e.message);
      }
      if (alive) timer = setTimeout(poll, 1000);
    };
    poll();
    return () => {
      alive = false;
      clearTimeout(timer);
    };
  }, [boot]);

  // Hot reload completion watch
  useEffect(() => {
    if (!reload) return;
    if (instance !== reload.instance || status.control_error) {
      setReload(null);
      return;
    }
    if (!status.control) return;
    const state = status.control;
    if (state.request_id === reload.request_id && state.status !== 1) {
      setReload(null);
      setApplication({
        processId: status.record?.process_id,
        state: state.status === 2 ? "applied" : "failed",
      });
      if (state.status !== 2) {
        setNotice({
          error: true,
          text:
            (state.status === 3 ? "已保存，需要重启：" : "已保存，应用失败：") + state.message,
        });
      }
    }
  }, [status.control, status.control_error, instance, reload]);

  // Window close guard
  useEffect(() => {
    window.requestDesktopClose = () => {
      if (pendingRef.current) {
        setNotice({ text: "请等待当前操作完成后关闭。" });
        return;
      }
      if (modal) {
        requestModalClose();
        return;
      }
      if (anyDirty) {
        setModal({
          kind: "close",
          title: "关闭工作空间",
          description: `未保存：${unsavedNames}。关闭会丢弃这些修改，正在运行的程序会继续运行。`,
        });
      } else {
        rpc("window_close").catch((e) => setNotice({ error: true, text: e.message }));
      }
    };
    return () => delete window.requestDesktopClose;
  }, [anyDirty, modal, unsavedNames]);

  // View transitions & scroll restoration
  useLayoutEffect(() => {
    viewport.current?.scrollTo(0, returnScroll.current ?? 0);
    returnScroll.current = null;
    const previous = lastView.current;
    lastView.current = { page, tab };
    if (sceneSource.current) {
      const surface = workspace.current?.querySelector(
        page === "scenario" ? ".observation-surface" : ".preview-surface",
      );
      const animation = expandScene(surface, sceneSource.current);
      sceneSource.current = null;
      return () => animation?.cancel();
    }
    const content =
      previous.page !== page
        ? workspace.current
        : page === "tuning" && previous.tab !== tab
          ? tuningLayout.current
          : null;
    if (!content?.animate || matchMedia("(prefers-reduced-motion: reduce)").matches) return;
    const animation = content.animate([{ opacity: 0.78 }, { opacity: 1 }], {
      duration: 120,
      easing: "ease-out",
    });
    return () => animation.cancel();
  }, [page, tab, mouseSection]);

  // Focus field on validation jump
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
  }, [focusField, busy, page, tab, selected]);

  const valuesUpdate = useCallback(
    (changes) =>
      setDrafts((current) => {
        const profile = current[selected];
        return {
          ...current,
          [selected]: { ...profile, values: { ...profile.values, ...changes } },
        };
      }),
    [selected],
  );

  const setValue = useCallback(
    (path, value) => {
      valuesUpdate({ [path]: value });
      setNotice((current) =>
        current?.field?.profileId === selected &&
        current.field.path === path &&
        isFieldValid(
          boot.fields.find((field) => field.path === path),
          value,
        )
          ? null
          : current,
      );
    },
    [boot, selected, valuesUpdate],
  );

  const applyResult = (result) => {
    if (result.status) {
      ++statusEpoch.current;
      setStatus(result.status);
      if (result.status.record) {
        setApplication({ processId: result.status.record.process_id, state: "applied" });
      }
    }
    if (result.profile) remember(result.profile);
    if (result.error) {
      if (result.profile && owned) {
        setApplication({ processId: active.process_id, state: "failed" });
      }
      setNotice({ error: true, text: result.error });
    } else if (result.reload) {
      const r = result.reload;
      setApplication({
        processId: active?.process_id,
        state: r.status === 2 ? "applied" : r.status === 1 ? "pending" : "failed",
      });
      setReload(r.status === 1 ? { ...r, instance } : null);
      if (![1, 2].includes(r.status)) {
        setNotice({
          error: true,
          text: (r.status === 3 ? "已保存，需要重启：" : "已保存，应用失败：") + r.message,
        });
      }
    } else if (result.message) {
      if (result.profile && owned && !result.status) setApplication(null);
      if (!result.profile) setNotice({ text: result.message });
    }
  };

  const proposal = (candidate = draft, { revealError = true } = {}) => {
    const invalid = boot.fields.find(
      (field) =>
        !field.readonly &&
        (!isFieldValid(field, candidate.values[field.path], candidate.values) ||
          (field.path === "gamepad.output_transfer.outer_deadzone" &&
            candidate.values["gamepad.output_transfer.deadzone"] +
              candidate.values[field.path] >=
              1)),
    );
    if (!invalid) return candidate;
    if (revealError) {
      setSelected(candidate.id);
      const section = behaviorSectionFor(invalid.path);
      const fieldId = "f-" + invalid.path;
      if (mouseUI && invalid.path.startsWith("mouse.")) {
        setMouseSection(mouseUI.sectionFor(invalid.path));
        enterPage("mouse", null, fieldId);
      } else if (mouseUI && invalid.path.startsWith("runtime.vision.")) {
        enterPage("perception", null, fieldId);
      } else if (mouseUI || invalid.path.startsWith("mouse.")) {
        setNotice({ error: true, text: "请在对应助手中检查「" + invalid.label + "」。" });
      } else if (invalid.group === "响应标定" || invalid.group === "响应曲线") {
        enterPage("curves", null, fieldId);
      } else if (section) {
        editBehavior(section, fieldId);
      } else {
        enterPage("feedback", null, fieldId);
      }
    }
    const error = Error(
      invalid.path === "gamepad.output_transfer.outer_deadzone" &&
        candidate.values["gamepad.output_transfer.deadzone"] +
          candidate.values[invalid.path] >=
          1
        ? "起点与终点死区之和须小于 100%。"
        : `请检查「${invalid.label}」，当前值无效。`,
    );
    error.field = { profileId: candidate.id, path: invalid.path };
    throw error;
  };

  const save = (apply) =>
    safely("正在校验并保存…", async () =>
      applyResult(await rpc("save", { ...proposal(), apply })),
    );

  const start = (candidate = draft, confirmed_runtime = null, device = null) =>
    safely("正在校验启动配置…", async () => {
      const result = await rpc("start", {
        ...proposal(candidate),
        ...(device ? { input_mode: "mouse", mouse_device: device } : {}),
        confirmed_runtime,
      });
      if (result.needs_model_sync) {
        setModal({
          kind: "modelSync",
          title: "同步模型规格",
          description: "模型实际输入与当前设置不同。确认后更新草稿，再继续启动。",
          changes: result.needs_model_sync,
          device,
          candidate,
          confirmed_runtime,
        });
        return;
      }
      if (result.needs_restart) {
        setModal({
          kind: "restart",
          title: owned ? "重启当前配置" : "切换运行配置",
          confirmLabel: owned
            ? dirty(candidate)
              ? "保存并重启"
              : "重启配置"
            : "切换运行配置",
          description: owned
            ? result.restart_fields?.length
              ? `${result.restart_fields.join("、")}需要重启配置才能生效。其他修改将一并应用。`
              : dirty(candidate)
              ? `保存「${candidate.name}」后重启，使修改生效。`
              : `重启并载入已保存的「${candidate.name}」。`
            : `校验并保存「${candidate.name}」后，停止正在运行的配置，再启动「${candidate.name}」。`,
          identity: result.needs_restart,
          candidate,
        });
        return;
      }
      applyResult(result);
    });

  // Ctrl+S shortcut
  useEffect(() => {
    const key = (e) => {
      if ((e.ctrlKey || e.metaKey) && e.key === "s") {
        if (e.defaultPrevented) return;
        e.preventDefault();
        if (!modal && !busy && !e.target.closest?.('[role="dialog"], [role="menu"]')) {
          if (page === "curveLibrary") curveSaveRef.current?.();
          else if (
            draft &&
            !transitioning &&
            mode !== "pending" &&
            (dirty(draft) || canApply)
          ) {
            save(canApply);
          }
        }
      }
    };
    document.addEventListener("keydown", key);
    return () => document.removeEventListener("keydown", key);
  }, [draft, modal, busy, page, tab, previewMode, owned, mode, transitioning, canApply]);

  // Persist selected profile
  useEffect(() => {
    if (!selected || !boot) return;
    const alreadySelected = !selectionInitialized.current && selected === boot.selected;
    selectionInitialized.current = true;
    if (!alreadySelected) {
      rpc("select", { id: selected }).catch((e) => setNotice({ error: true, text: e.message }));
    }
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
      if (result) {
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
      }
    });

  const chooseImport = () =>
    safely("正在读取配置文件…", async () => {
      const result = await rpc("import_choose");
      if (result) {
        setModal({
          kind: "import",
          title: "导入独立配置",
          ...result,
          game: result.choices[0],
        });
      }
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
        editBehavior("perception");
        setNotice({
          text: `${m.kind === "create" ? "已创建配置" : "已创建副本"}“${p.name}”`,
        });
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
        if (selected === target.id) {
          setSelected(Object.keys(drafts).find((id) => id !== target.id) ?? null);
        }
        setNotice({ text: "已移至可恢复备份：" + archive });
      } else if (m.kind === "import") {
        const p = await rpc("import", {
          token: m.token,
          name: m.name,
          game: m.game,
        });
        remember(p);
        setSelected(p.id);
        editBehavior("perception");
        setNotice({ text: `已导入配置“${p.name}”` });
      } else if (m.kind === "raw") {
        const p = await rpc("raw_apply", { ...draft, text: m.text });
        setDraft(p);
        setNotice({ text: "完整配置已校验并载入草稿，尚未保存。" });
      } else if (m.kind === "close") {
        await rpc("window_close");
      } else if (m.kind === "reload") {
        remember(await rpc("reload", { id: draft.id }));
        setNotice({ text: "已重新载入保存的配置，未保存的配置修改已放弃。" });
      } else if (m.kind === "reset") {
        setDraft(await rpc("reset", draft));
        setNotice({ text: "初始参数已载入草稿。" });
      } else if (m.kind === "modelSelect" || m.kind === "modelUnlink") {
        setDraft({
          ...m.candidate,
          values: { ...m.candidate.values, ...m.changes },
        });
      }
      setModal(null);
    });
  };

  const modalAction = () => {
    if (modal.kind === "mouseStart") {
      setModal(null);
      start(modal.candidate, null, modal.device);
    } else if (modal.kind === "modelSync") {
      const candidate = {
        ...modal.candidate,
        values: { ...modal.candidate.values, ...modal.changes },
      };
      setDraft(candidate);
      setModal(null);
      start(candidate, modal.confirmed_runtime, modal.device);
    } else if (modal.kind === "restart") {
      const m = modal;
      setModal(null);
      start(m.candidate, m.identity);
    } else {
      submitModal();
    }
  };

  const groups = useMemo(
    () => (boot ? Object.groupBy(boot.fields, (f) => f.group) : {}),
    [boot],
  );

  // The HTML skeleton is already visible while the bridge loads. Avoid a
  // second, empty copy of the navigation and title bar behind it.
  if (!boot && !connection) return null;

  const namedModal = (kind, title, profile = draft, origin) =>
    setModal({
      kind,
      title,
      origin,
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

  const historyItem = (profile) => ({
    label: "历史与对比…",
    disabled: !!catalogState,
    action: (event) => setModal({
      kind: "history",
      title: "配置历史与对比",
      origin: dialogOrigin(event),
      profileId: profile.id,
      current: profile,
      saved: dirty(profile) ? saved[profile.id] : null,
      peers: Object.values(drafts).filter((p) => p.id !== profile.id)
        .map((p) => ({ profile: p, dirty: dirty(p) })),
    }),
  });

  const restoreHistory = (stamp, preview) =>
    safely("正在校验历史版本…", async () => {
      const { id, revision } = modal.current;
      const restored = await rpc("history_restore", { id, revision, stamp, preview });
      setDraft(restored);
      setSelected(id);
      setModal(null);
      setNotice({ text: "历史参数和曲线已载入草稿。保存后写入配置，当前运行状态不变。" });
    });

  const profileActions = (profile) => [
    historyItem(profile),
    {
      label: "重命名…",
      action: (event) => namedModal("rename", "重命名配置", profile, dialogOrigin(event)),
    },
    {
      label: "复制配置…",
      action: (event) => namedModal("copy", "复制配置", profile, dialogOrigin(event)),
    },
    {
      label: "导出配置…",
      action: () =>
        safely("正在导出配置…", async () => {
          const path = await rpc("export_profile", proposal(profile));
          return path ? "已导出到 " + path : undefined;
        }),
    },
    null,
    {
      label: "删除配置…",
      danger: true,
      disabled: !otherEdition && active?.profile_id === profile.id,
      action: (event) =>
        setModal({
          kind: "delete",
          origin: dialogOrigin(event),
          title: `删除「${profile.name}」？`,
          profileId: profile.id,
          description: "已保存的配置会移入备份。未保存的修改会丢失。",
        }),
    },
  ];

  const menuItems = [
    { label: "管理配置", disabled: !!catalogState, action: () => enterPage("profiles") },
    ...(draft
      ? [
          null,
          ...(owned && dirty(draft) && (canApply || needsRestart)
            ? [{ label: "仅保存配置", action: () => save(false) }]
            : []),
          ...(owned && !mouseUI && !needsRestart && canLaunch
            ? [
                {
                  label: "重启当前配置…",
                  action: () => start(),
                  disabled: transitioning || mode === "pending" || mode === "checking",
                },
              ]
            : []),
          {
            label: "编辑完整配置…",
            action: (event) => {
              const origin = dialogOrigin(event);
              return safely("正在生成配置草稿…", async () => {
                const text = await rpc("raw", proposal());
                setModal({
                  kind: "raw",
                  origin,
                  title: "完整配置（当前草稿）",
                  text,
                  initialText: text,
                });
              });
            },
          },
          null,
          {
            label: "重新载入已保存内容…",
            action: (event) =>
              setModal({
                kind: "reload",
                origin: dialogOrigin(event),
                title: "重新载入配置",
                description: "将丢弃未保存的修改，读取上次保存的配置。",
              }),
          },
          historyItem(draft),
          {
            label: "恢复初始参数…",
            action: (event) =>
              setModal({
                kind: "reset",
                origin: dialogOrigin(event),
                title: "恢复初始参数",
                description: "将初始参数和曲线载入草稿，保存后写入配置文件。",
              }),
          },
        ]
      : []),
  ];

  const runState =
    owned && status.initialized
      ? needsRestart
        ? "运行中 · 待重启"
        : mode === "pending" || (reload && reload.instance === instance)
          ? "运行中 · 等待应用"
          : canApply && appliedState === "failed"
            ? "运行中 · 应用失败"
            : canApply
              ? "运行中 · 待应用"
              : appliedState === "applied"
                ? "运行中 · 已应用"
                : "运行中"
      : phases[status.phase] ?? "正在读取";

  const feedbackStatus = statusError ? {} : status;
  const runningProfile = active && !otherEdition
    ? drafts[active.profile_id]?.name ?? (owned ? draft.name : "未知配置")
    : null;
  const processing = !!busy || transitioning;
  const unsaved = dirty(draft);

  let primaryLabel, primaryAction;
  if (otherEdition) {
    primaryLabel = unsaved ? "保存配置" : runningMouse ? "鼠标运行中" : "手柄运行中";
    if (unsaved) primaryAction = () => save(false);
  } else if (mouseUI) {
    if (draft) [primaryLabel, primaryAction] = mouseUI.primary({
      draft, unsaved, save, active, needsRestart, visionEnabled, setValue, selectedModel, discovery,
      phase: ["starting", "stopping"].includes(status.phase) ? phases[status.phase] : null,
      onInputPage: mousePage && mouseSection === "input",
      openInput: () => { switchPage("mouse"); setMouseSection("input"); },
      confirm: (event, modal) => setModal({ ...modal, origin: dialogOrigin(event) }),
    });
  } else if (!owned) {
    if (unsaved) {
      primaryLabel = "保存配置";
      primaryAction = () => save(false);
    } else if (canLaunch) {
      primaryLabel = active ? "切换运行配置" : "启动配置";
      primaryAction = () => start();
    }
  } else if (transitioning || mode === "checking" || mode === "inactive") {
    primaryLabel = transitioning ? phases[status.phase] : "正在核对配置…";
  } else if (mode === "pending" || (!needsRestart && reload?.instance === instance)) {
    primaryLabel = "等待应用";
  } else if (needsRestart && canLaunch) {
    primaryLabel = unsaved ? "保存并重启" : "重启配置";
    primaryAction = () => start();
  } else if (canApply) {
    primaryLabel = unsaved
      ? "保存并应用"
      : appliedState === "failed"
        ? "重试应用"
        : "应用已保存配置";
    primaryAction = () => save(true);
  } else if (unsaved) {
    primaryLabel = "保存配置";
    primaryAction = () => save(false);
  } else {
    primaryLabel =
      mode === "invalid" ? "配置待核对" : needsRestart ? "重启配置" : "运行中";
  }

  const showingModel = page === "perception" || (page === "tuning" && tab === "perception");

  const renderModel = () => (
    <section {...material("card")} className="tuning-panel model-section">
      <div className="model-file">
        <div className="model-name">
          <div className="model-name-row">
            <div className="field-label" style={{ flex: "0 1 auto" }}>
              <h2>识别模型</h2>
              <FieldHelp
                field={boot.fields.find((f) => f.path === "runtime.vision.model_path")}
                value={draft.values["runtime.vision.model_path"]}
              />
            </div>
            <span className={"model-badge " + (selectedModel ? "bound" : "unbound")}>
              {selectedModel ? "已绑定" : "未绑定"}
            </span>
          </div>
          <strong className="copyable" title={selectedModel || undefined}>
            {modelName(selectedModel) || "尚未绑定 TensorRT 模型"}
          </strong>
          {selectedModel && (
            <p className="small muted">
              输入张量 {draft.values["runtime.vision.tensor_width"]} ×{" "}
              {draft.values["runtime.vision.tensor_height"]} px
            </p>
          )}
        </div>
        <div className="model-actions">
          <button id="model-picker" onClick={chooseModel}>
            {selectedModel ? "更换模型…" : "选择模型…"}
          </button>
          {selectedModel && (
            <Menu
              label="模型操作"
              items={[
                {
                  label: "解除绑定…",
                  action: () =>
                    setModal({
                      kind: "modelUnlink",
                      title: `解除「${modelName(selectedModel)}」的绑定？`,
                      description:
                        "保存后解除此配置的模型绑定，保留模型文件。" +
                        (owned ? "正在运行的助手继续使用已载入的模型。" : ""),
                      candidate: draft,
                      changes: { "runtime.vision.model_path": "" },
                    }),
                },
              ]}
            />
          )}
        </div>
      </div>
    </section>
  );

  const renderControllerSettings = () => {
    const values = draft.values;
    const autoSelect = values["runtime.input.auto_detect"];
    const selectedId = values["runtime.input.device_id"];
    const controllerIndex = groups["输入设备"]?.find(
      (f) => f.path === "runtime.input.controller_index",
    );
    return (
      <div className="controller-settings">
        <div className="row field-row device-select-row">
          <div className="field-label">
            <label htmlFor="input-device">输入手柄</label>
          </div>
          <div className="rowcontrol">
            <Select
              id="input-device"
              value={autoSelect ? "auto" : selectedId}
              onChange={(event) => {
                const id = event.target.value;
                const device = devices.find((item) => item.id === id);
                valuesUpdate({
                  "runtime.input.auto_detect": id === "auto",
                  "runtime.input.device_id": device?.id ?? "",
                  "runtime.input.device_name": device?.name ?? "",
                });
              }}
            >
              <option value="auto">自动选择</option>
              {!autoSelect && !devices.some((device) => device.id === selectedId) && (
                <option value={selectedId}>
                  {values["runtime.input.device_name"] ||
                    (selectedId ? "已保存的手柄（未检测到）" : "XInput 手柄")}
                </option>
              )}
              {devices.map((device) => (
                <option key={device.id} value={device.id}>
                  {device.name}
                </option>
              ))}
            </Select>
            <IconButton
              className="icon-button quiet"
              label="刷新手柄列表"
              onClick={() =>
                safely("正在查找手柄…", async () => {
                  const list = await rpc("devices");
                  setDevices(list);
                  return list.length ? `找到 ${list.length} 个手柄` : "未找到手柄，请检查连接。";
                })
              }
            >
              <RefreshCw size={15} />
            </IconButton>
          </div>
        </div>
        {controllerIndex && (
          <Field
            field={controllerIndex}
            value={values[controllerIndex.path]}
            onChange={(value) => setValue(controllerIndex.path, value)}
          />
        )}
      </div>
    );
  };

  const renderDiagnostics = () => (
    <details className="disclosure device-diagnostics">
      <summary>
        <span className="disclosure-name">诊断记录</span>
        {captureNote && <span className="small muted capture-summary">{captureNote}</span>}
        <ChevronRight className="disclosure-chevron" size={16} />
      </summary>
      <div className="inside">
        <div className="row field-row">
          <div className="field-label">
            <label htmlFor="performance-capture">性能采集</label>
            <FieldHelp
              field={{
                label: "性能采集",
                help: "记录每帧耗时、GPU 占用和游戏帧时间，最多 12 小时。开关立即生效，结束后保留日志。",
              }}
            />
          </div>
          <input
            id="performance-capture"
            type="checkbox"
            className="switch"
            checked={!!status.capture?.enabled}
            disabled={!!active || !status.capture}
            aria-describedby={active || captureNote ? "performance-capture-state" : undefined}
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
        {(active || captureNote) && (
          <p className="note capture-status copyable" id="performance-capture-state" role="status">
            {[captureNote, active && "停止配置后可更改。"].filter(Boolean).join(" ")}
          </p>
        )}
        {draft &&
          (groups["诊断记录"] ?? []).map((f) => (
            <Field
              key={f.path}
              field={f}
              value={draft.values[f.path]}
              onChange={(v) => setValue(f.path, v)}
            />
          ))}
      </div>
    </details>
  );

  return (
    <>
      <div className="app" {...material("foundation")}>
        <BrandHeader mouse={!!mouseUI} />

        <TopBar
          boot={boot}
          busy={busy}
          draft={draft}
          drafts={drafts}
          selected={selected}
          catalogState={catalogState}
          dirty={dirty}
          menuItems={menuItems}
          visionEnabled={visionEnabled}
          mouse={!!mouseUI}
          selectedModel={selectedModel}
          showingModel={showingModel || (mousePage && mouseSection === "input")}
          active={otherEdition ? null : active}
          owned={owned}
          mode={mode}
          plan={plan}
          processing={processing}
          primaryLabel={primaryLabel}
          primaryAction={primaryAction}
          canApply={canApply}
          onSelectProfile={(id) => {
            setReturnView(null);
            setSelected(id);
          }}
          onChangeLaunchMode={(enabled) => setValue("runtime.vision.enabled", enabled)}
          onOpenModelPicker={() => editBehavior("perception", "model-picker")}
          onStop={() => safely("正在停止配置…", () => rpc("stop", { input_mode: mouseUI ? "mouse" : "gamepad" }))}
          onWindowError={(text) => setNotice({ error: true, text })}
        />

        <Sidebar
          navigation={mouseUI?.navigation}
          page={page}
          boot={boot}
          busy={busy}
          onSwitchPage={switchPage}
          appearance={appearance}
          themeSaving={themeSaving}
          onSaveTheme={saveTheme}
          statusPhase={feedbackStatus.phase}
          hasActive={!!active}
        />

        <div className="main-stage">
          <div className="alerts-stack">
            {notice && (
              <div
                className={"notice " + (notice.error ? "error" : "")}
                role={notice.error ? "alert" : "status"}
              >
                <span className="copyable">{notice.text}</span>
                <IconButton label="收起提示" onClick={() => setNotice(null)}>
                  <X size={15} />
                </IconButton>
              </div>
            )}
            {catalogState?.error && (
              <div className="runtime-failure" role="alert">
                <span className="copyable">配置列表读取失败：{catalogState.error}</span>
                <button onClick={() => setCatalogState("loading")}>重新读取配置列表</button>
              </div>
            )}
            {active?.state_warning && (
              <div className="notice" role="status">
                <span>{active.state_warning}</span>
              </div>
            )}
            {statusError && (
              <div className="notice error" role="alert">
                <span className="copyable">运行状态读取失败，正在重连：{statusError}</span>
              </div>
            )}
            {feedbackStatus.phase === "failed" && (
              <div className="runtime-failure" role="alert">
                <span>
                  运行失败：
                  {status.error?.split("\n").filter(Boolean).at(-1) || "请查看日志"}
                </span>
                <button onClick={logs}>查看日志</button>
              </div>
            )}
          </div>

          <main className="viewport">
            <div ref={workspace} className="workspace">
              {!boot ? (
                connection && (
                  <div className="empty" role="alert">
                    <h1>{connection}</h1>
                    <button className="primary" onClick={() => location.reload()}>
                      重试连接
                    </button>
                  </div>
                )
              ) : (
                <>
                  <div className="heading">
                    <div className="heading-title">
                      {returnView && (
                        <button className="quiet" disabled={!!busy} onClick={goBack}>
                          <ArrowLeft size={15} />
                          返回
                          {returnView.page === page && page === "tuning"
                            ? behaviorTabs.find(([id]) => id === returnView.tab)[1]
                            : TITLES[returnView.page]}
                        </button>
                      )}
                      <h1>{TITLES[page]}</h1>
                    </div>

                    {page === "profiles" && (
                      <div className="heading-actions">
                        <div className="profile-search">
                          <div
                            id="profile-filter"
                            className="profile-search-slot"
                            inert={!searchOpen}
                            aria-hidden={!searchOpen}
                          >
                            <input
                              ref={searchInput}
                              type="search"
                              className="text-field"
                              aria-label="按配置名称搜索"
                              placeholder="搜索配置"
                              value={profileQuery ?? ""}
                              onChange={(event) => setProfileQuery(event.target.value)}
                              onKeyDown={(event) => {
                                if (event.key === "Escape" && !event.nativeEvent.isComposing) {
                                  event.preventDefault();
                                  setProfileQuery(null);
                                  searchTrigger.current?.focus();
                                }
                              }}
                            />
                          </div>
                          <button
                            ref={searchTrigger}
                            className="icon-button quiet"
                            aria-expanded={searchOpen}
                            aria-controls="profile-filter"
                            title={profileQuery === null ? "搜索配置" : "收起搜索"}
                            aria-label={profileQuery === null ? "搜索配置" : "收起搜索"}
                            onClick={() => setProfileQuery(profileQuery === null ? "" : null)}
                          >
                            {profileQuery === null ? <Search size={15} /> : <X size={15} />}
                          </button>
                        </div>
                        <button className="quiet" onClick={chooseImport} disabled={!!busy}>
                          <FolderOpen size={15} />
                          导入配置
                        </button>
                        <button
                          className="primary"
                          disabled={!!busy}
                          onClick={(event) =>
                            namedModal("create", "新建配置", draft, dialogOrigin(event))
                          }
                        >
                          <Plus size={15} />
                          新建配置
                        </button>
                      </div>
                    )}

                    {page === "scenario" && draft && (
                      <button className="quiet" disabled={!!busy} onClick={editStageResponse}>
                        编辑{previewMode === "acquire" ? "定位抓取" : "跟枪抓取"}参数
                      </button>
                    )}
                  </div>

                  {mousePage && draft && (
                    <div className="behavior-toolbar">
                      <div className="sectionnav" role="group" aria-label="鼠标设置分类">
                        {mouseUI.tabs.map(([id, label]) => (
                          <button key={id} className={mouseSection === id ? "active" : ""}
                            disabled={!!busy} aria-pressed={mouseSection === id}
                            onClick={() => setMouseSection(id)}>{label}</button>
                        ))}
                      </div>
                    </div>
                  )}
                  {page === "tuning" && draft && (
                    <div className="behavior-toolbar">
                      <div className="sectionnav" role="group" aria-label="行为分类">
                        {behaviorTabs.map(([id, label]) => (
                          <button
                            key={id}
                            className={tab === id ? "active" : ""}
                            disabled={!!busy}
                            aria-pressed={tab === id}
                            onClick={() => {
                              if (id !== tab) {
                                viewport.current?.scrollTo({ top: 0, behavior: "instant" });
                                setTab(id);
                              }
                            }}
                          >
                            {label}
                          </button>
                        ))}
                      </div>
                    </div>
                  )}

                  <fieldset ref={viewport} className="workspace-fields" disabled={!!busy}>
                    {page === "profiles" ? (
                      <ProfilesView
                        profiles={profileMatches}
                        totalCount={Object.keys(drafts).length}
                        selected={selected}
                        active={otherEdition ? null : active}
                        dirty={dirty}
                        onSelectProfile={(id) => {
                          setSelected(id);
                          switchPage(home);
                        }}
                        profileActions={profileActions}
                      />
                    ) : mousePage && draft ? (
                      <mouseUI.Settings fields={groups["鼠标控制"]} values={draft.values}
                        setValue={setValue} active={active} discovery={discovery} section={mouseSection}
                        model={modelName(selectedModel)}
                        onModel={chooseModel} />
                    ) : page === "perception" && draft ? (
                      <div className="mouse-settings mouse-vision">
                        {renderModel()}
                        <BehaviorFields tab="perception" includeVisionTargets fields={boot.fields}
                          values={draft.values} setValue={setValue} />
                      </div>
                    ) : page === "feedback" ? (
                      <>
                        <Feedback status={feedbackStatus} logs={logs} run={safely} mouseEdition={!!mouseUI}>
                          {!mouseUI && draft && renderControllerSettings()}
                        </Feedback>
                        {!mouseUI && !runningMouse && renderDiagnostics()}
                      </>
                    ) : page === "curveLibrary" || (page === "curves" && draft) ? (
                      <Suspense fallback={<p role="status" className="small muted">正在读取曲线…</p>}>
                        <CurveWorkspace
                          active={!!active}
                          view={page === "curveLibrary" ? "library" : "transfer"}
                          draft={draft}
                          seeds={boot.seeds}
                          cache={curveWorkspaceCache.current}
                          saveRef={curveSaveRef}
                          onStateChange={setCurveDraftPending}
                          fields={boot.fields.filter((f) => f.group === "响应标定")}
                          setValue={setValue}
                          run={safely}
                          onApply={(curve, changes) => {
                            setDraft({
                              ...draft,
                              curve,
                              values: { ...draft.values, ...changes },
                            });
                          }}
                        />
                      </Suspense>
                    ) : !draft ? (
                      <div className="empty">
                        <h2>暂无配置</h2>
                        <button className="primary" onClick={() => switchPage("profiles")}>
                          打开配置管理
                        </button>
                      </div>
                    ) : null}

                    {!mouseUI && draft && (
                      <div hidden={page !== "tuning" && page !== "scenario"}>
                        <div
                          ref={tuningLayout}
                          className={
                            "split tuning-layout " +
                            (page === "scenario"
                              ? "preview-detail"
                              : tab === "target"
                                ? ""
                                : "without-preview")
                          }
                        >
                          <div key={tab} hidden={page === "scenario"}>
                            {page === "tuning" && (
                              <>
                                {tab === "perception" && renderModel()}
                                <BehaviorFields
                                  tab={tab}
                                  fields={boot.fields}
                                  values={draft.values}
                                  setValue={setValue}
                                />
                              </>
                            )}
                          </div>
                          <div
                            hidden={
                              page !== "scenario" && (page !== "tuning" || tab !== "target")
                            }
                          >
                            <Preview
                              key={selected}
                              draft={draft}
                              valuesJson={geometryValuesJson}
                              disabled={!!busy}
                              modelWidth={
                                selectedModel ? draft.values["runtime.vision.tensor_width"] : null
                              }
                              modelHeight={
                                selectedModel ? draft.values["runtime.vision.tensor_height"] : null
                              }
                              mode={previewMode}
                              setMode={setPreviewMode}
                              active={
                                page === "scenario" || (page === "tuning" && tab === "target")
                              }
                              detailed={page === "scenario"}
                              onOpenDetails={openScenario}
                            />
                          </div>
                        </div>
                      </div>
                    )}
                  </fieldset>
                </>
              )}
            </div>
          </main>
        </div>

        {boot && (
          <RuntimeStrip
            mouseEdition={!!mouseUI}
            status={feedbackStatus}
            state={statusError ? "状态未知" : runState}
            profileName={statusError ? null : runningProfile}
          />
        )}
      </div>

      <ModalHost
        modal={modal}
        setModal={setModal}
        busy={busy}
        boot={boot}
        onClose={requestModalClose}
        onSubmit={modalAction}
        onRestoreHistory={restoreHistory}
        onRefreshLogs={logs}
      />
    </>
  );
}
