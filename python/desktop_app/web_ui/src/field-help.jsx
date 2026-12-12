import React from 'react';
import { Popover } from 'radix-ui';
import { X } from 'lucide-react';
import { fmt } from './bridge';
import { frostedMaterial } from './materials';

export const fieldNumber = (field, value) => typeof value === 'number' ? fmt(value * (field.scale ?? 1)) : value;
export function fieldDisplayValue(field, value) {
  if (field.path?.endsWith('_vertical_initial_scale') && value === 0) return '跟随水平';
  if (field.path?.endsWith('_initial_scale') && value === 0) return '默认值';
  if (value === '' || value == null || (typeof value === 'number' && !Number.isFinite(value))) return '未填写';
  if (field.kind === 'bool') return value ? '开启' : '关闭';
  if (field.choices) return field.choices[value] ?? '未选择';
  const unit = field.unit ? (field.unit === '%' ? '%' : ' ' + field.unit) : '';
  return String(fieldNumber(field, value)) + unit;
}

export const FieldHelp = React.memo(function FieldHelp({ field, value }) {
  if (!field.help) return null;
  const text = fieldDisplayValue(field, value);
  return <Popover.Root>
    <Popover.Trigger asChild><button type="button" className="help" aria-label={'说明：' + field.label}>?</button></Popover.Trigger>
    <Popover.Portal><Popover.Content className="field-help" {...frostedMaterial()} sideOffset={8} collisionPadding={16} aria-label={field.label + '说明'}>
      <div className="field-help-heading"><strong>{field.label}</strong><Popover.Close aria-label="关闭说明"><X size={15}/></Popover.Close></div>
      <p className="copyable">{field.help.split('$value').map((part, index) => <React.Fragment key={index}>{index > 0 && <strong className="field-help-value">{text}</strong>}{part}</React.Fragment>)}</p>
      {field.hot_reload === false && <p className="field-help-timing">重启后生效</p>}
    </Popover.Content></Popover.Portal>
  </Popover.Root>;
});
