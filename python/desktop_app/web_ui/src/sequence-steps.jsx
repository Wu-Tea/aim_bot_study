import React, { useState } from "react";
import { closestCenter, defaultDropAnimationSideEffects, DndContext, DragOverlay, KeyboardSensor, MeasuringStrategy,
  PointerSensor, useSensor, useSensors } from "@dnd-kit/core";
import { arrayMove, SortableContext, sortableKeyboardCoordinates, useSortable,
  verticalListSortingStrategy } from "@dnd-kit/sortable";
import { CSS } from "@dnd-kit/utilities";
import { GripVertical, Trash2 } from "lucide-react";
import { IconButton, Select } from "./controls";

const verticalOnly = [({ transform }) => ({ ...transform, x: 0 })];
const measuring = { droppable: { strategy: MeasuringStrategy.Always } };
const instructions = { draggable: "空格拿起步骤，上下方向键调整位置，空格放下，Esc 取消。" };
const dropAnimation = { duration: 150, easing: "ease-out",
  sideEffects: defaultDropAnimationSideEffects({ styles: { active: { opacity: "0" } } }) };
const animateLayoutChanges = ({ isSorting, wasDragging, oldIndex, index }) => isSorting || wasDragging || oldIndex !== index;

function Step({ step, index, field, defaultGap, onEdit, onRemove, single }) {
  const sort = useSortable({ id: step.id, disabled: single, animateLayoutChanges,
    transition: { duration: 150, easing: "ease-out" } });
  const label = field.label + "第 " + (index + 1) + " 步";
  return <li ref={sort.setNodeRef} data-step={step.id} className="sequence-step"
    data-dragging={sort.isDragging || undefined}
    style={{ transform: CSS.Translate.toString(sort.transform), transition: sort.transition }}>
    <button type="button" ref={sort.setActivatorNodeRef} {...sort.attributes} {...sort.listeners}
      className="step-grip" aria-label={"拖动" + label} title="拖动排序" disabled={single}><GripVertical /></button>
    <Select aria-label={label} value={step.key} onChange={e => onEdit({ key: e.target.value })}>
      {Object.entries(field.sequence_keys).map(([key, text]) => <option value={key} key={key}>{text}</option>)}
    </Select>
    <label className="step-wait">等待
      <span className="number"><input type="number" required min="0" max="5000" step="1"
        aria-label={label + "等待"} title="松开此键后等待的时间，末步的等待用于循环衔接"
        value={step.wait ?? defaultGap}
        onChange={e => onEdit({ wait: e.target.value })} /><span>ms</span></span>
    </label>
    <IconButton className="step-remove" label={"删除" + label} onClick={onRemove}><Trash2 /></IconButton>
  </li>;
}

export default function SequenceSteps({ steps, field, defaultGap, onChange, onRemove }) {
  const [dragId, setDragId] = useState(null);
  const sensors = useSensors(useSensor(PointerSensor, { activationConstraint: { distance: 4 } }),
    useSensor(KeyboardSensor, { coordinateGetter: sortableKeyboardCoordinates, scrollBehavior: "auto" }));
  const indexOf = id => steps.findIndex(step => step.id === id);
  const active = steps.find(step => step.id === dragId);
  const position = over => over ? "第 " + (indexOf(over.id) + 1) + " 步" : "原位置";
  const announcements = {
    onDragStart: ({ active }) => "已拿起" + position(active),
    onDragOver: ({ over }) => "移至" + position(over),
    onDragEnd: ({ over }) => "已放到" + position(over),
    onDragCancel: () => "已取消排序",
  };
  return <DndContext sensors={sensors} collisionDetection={closestCenter} modifiers={verticalOnly} measuring={measuring}
    accessibility={{ screenReaderInstructions: instructions, announcements }}
    onDragStart={({ active }) => setDragId(active.id)} onDragCancel={() => setDragId(null)}
    onDragEnd={({ active, over }) => {
      setDragId(null);
      const from = indexOf(active.id), to = indexOf(over?.id);
      if (from >= 0 && to >= 0 && from !== to) onChange(arrayMove(steps, from, to));
    }}>
    <SortableContext items={steps.map(step => step.id)} strategy={verticalListSortingStrategy}>
      <ol>{steps.map((step, i) => <Step key={step.id} step={step} index={i} field={field}
        single={steps.length === 1} defaultGap={defaultGap} onRemove={() => onRemove(i)}
        onEdit={patch => onChange(steps.map(item => item.id === step.id ? { ...item, ...patch } : item))} />)}</ol>
    </SortableContext>
    <DragOverlay dropAnimation={matchMedia("(prefers-reduced-motion: reduce)").matches ? null : dropAnimation}
      transition={activatorEvent => activatorEvent instanceof KeyboardEvent &&
        !matchMedia("(prefers-reduced-motion: reduce)").matches ? "transform 150ms ease-out" : undefined}>
      {active && <div className="sequence-step step-overlay" aria-hidden="true"><GripVertical />
        <span className="overlay-key">{field.sequence_keys[active.key]}</span>
        <small className="step-wait">等待　{active.wait ?? defaultGap} ms</small><Trash2 /></div>}
    </DragOverlay>
  </DndContext>;
}
