import { Activity, FolderKanban, Mouse, ScanLine } from "lucide-react";
import { mount } from "../mount";
import { MouseSettings, mouseSectionFor, mouseTabs } from "../mouse-settings";
import { mouseName } from "./discovery";

const navigation = [
  { label: "当前配置", items: [
    { id: "mouse", label: "鼠标控制", Icon: Mouse },
    { id: "perception", label: "画面感知", Icon: ScanLine },
  ] },
  { label: "资源库", items: [{ id: "profiles", label: "配置管理", Icon: FolderKanban }] },
  { label: "运行与诊断", items: [
    { id: "feedback", label: "运行反馈", Icon: Activity, showStatusDot: true },
  ] },
];

function primary({ draft, unsaved, save, active, needsRestart, phase, visionEnabled, setValue,
  selectedModel, discovery, onInputPage, openInput, confirm }) {
  if (unsaved) return ["保存配置", () => save(false)];
  if (active) return [phase || (needsRestart ? "待重启鼠标" : "鼠标运行中")];
  if (!visionEnabled) return ["启用画面识别", () => setValue("runtime.vision.enabled", true)];
  if (!selectedModel) return [];
  if (!discovery.ready) return onInputPage ? ["启动鼠标"] : ["检查鼠标", openInput];
  return ["启动鼠标", (event) => confirm(event, {
    kind: "mouseStart", candidate: draft, device: discovery.device,
    title: "启动「" + draft.name + "」的鼠标控制？",
    description: "将接管鼠标 " + mouseName(discovery.device) +
      " 的移动、按键和滚轮。请先松开鼠标按键。可随时按 Ctrl + Alt + F12 退出。",
  })];
}

mount({ mouseUI: { navigation, Settings: MouseSettings, tabs: mouseTabs, sectionFor: mouseSectionFor, primary } });
