import React, { useLayoutEffect, useRef, useState } from "react";
import SequenceSteps from "./sequence-steps";
import { Plus } from "lucide-react";
import { Menu } from "./controls";
import "./sequence-editor.css";

let nextStepId = 0;
const newStep = (key, wait) => ({ id: "step-" + ++nextStepId, key, wait });
const readSteps = value => value ? value.split(",").map(token => newStep(...token.split("@"))) : [];

export default function SequenceEditor({ field, value = "", defaultGap = 50, repeat, onRepeat, visionEnabled, onChange }) {
  const [list, setList] = useState(() => ({ value, steps: readSteps(value) }));
  const card = useRef(null);
  const beforeHeight = useRef(null);
  const heightAnimation = useRef(null);
  const focusAfterRemoval = useRef(null);
  if (list.value !== value) setList({ value, steps: readSteps(value) });

  const steps = list.steps;
  const update = next => {
    if (next.length !== steps.length) beforeHeight.current = card.current.getBoundingClientRect().height;
    const text = next.map(step => step.wait === undefined ? step.key : step.key + "@" + step.wait).join(",");
    setList({ value: text, steps: next });
    onChange(text);
  };
  useLayoutEffect(() => {
    if (focusAfterRemoval.current) {
      const target = card.current.querySelector(focusAfterRemoval.current);
      target?.focus({ preventScroll: true });
      focusAfterRemoval.current = null;
    }
    const before = beforeHeight.current;
    beforeHeight.current = null;
    if (before == null) return;
    heightAnimation.current?.cancel();
    const after = card.current.getBoundingClientRect().height;
    if (before !== after && !matchMedia("(prefers-reduced-motion: reduce)").matches) {
      heightAnimation.current = card.current.animate([{ height: before + "px" }, { height: after + "px" }],
        { duration: 150, easing: "ease-out" });
    }
  }, [steps]);

  const headingId = "sequence-" + field.path;
  const original = field.path.endsWith(".upper") ? "按住连点开火键" : "触碰双击 △";
  return <div ref={card} id={"f-" + field.path} tabIndex={-1} role="group" aria-labelledby={headingId} className="sequence-editor">
    <div className="sequence-heading">
      <h3 id={headingId}>{field.label}</h3>
      <Menu label={field.label + "添加按键"} icon={<Plus size={16} />}
        title={!steps.length && visionEnabled ? "添加按键（当前：" + original + "）" : "添加按键"}
        items={Object.entries(field.sequence_keys).map(([key, label]) => ({ label, action: () => update([...steps, newStep(key)]) }))} />
    </div>
    {steps.length > 0 && <SequenceSteps field={field} steps={steps} defaultGap={defaultGap}
      onChange={update} onRemove={index => {
        const neighbor = steps[index + 1] ?? steps[index - 1];
        focusAfterRemoval.current = neighbor ? '[data-step="' + neighbor.id + '"] select' : ".sequence-heading button";
        update(steps.filter((_, i) => i !== index));
      }} />}
    {steps.length > 0 && <label className="sequence-repeat">按住循环
      <input className="switch" type="checkbox" aria-label={field.label + "按住循环"} checked={!!repeat}
        onChange={event => onRepeat(event.target.checked)} />
    </label>}
  </div>;
}
