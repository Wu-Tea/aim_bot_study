import React from "react";
import { DropdownMenu } from "radix-ui";
import { Ellipsis } from "lucide-react";
import { frostedMaterial, pickerMaterial } from "./materials";
// The native select still owns values, labels, events and keyboard navigation.
// React owns the displayed label: native selectedcontent can retain stale text
// when an existing option label changes without changing its selected value.
export function Select({ children, ...props }) {
  const options = React.Children.toArray(children);
  const selected = options.find((option) => String(option.props?.value) === String(props.value ?? props.defaultValue)) || options[0];
  return <select {...props} {...pickerMaterial()}><button type="button"><span className="select-current-label">{selected?.props?.children}</span></button>{children}</select>;
}
export function IconButton({ label, children, ...props }) {
  return (
    <button aria-label={label} title={label} {...props}>
      {children}
    </button>
  );
}
export function Menu({ items, disabled, label = "更多操作", icon = <Ellipsis size={19} />, title = label }) {
  return (
    <DropdownMenu.Root>
      <DropdownMenu.Trigger asChild>
        <IconButton
          className="icon-button"
          label={label}
          title={title}
          disabled={disabled}
        >
          {icon}
        </IconButton>
      </DropdownMenu.Trigger>
      <DropdownMenu.Portal>
        <DropdownMenu.Content
          {...frostedMaterial()}
          className="popup-menu"
          style={{ maxHeight: "var(--radix-dropdown-menu-content-available-height)", overflowY: "auto" }}
          sideOffset={8}
          collisionPadding={12}
        >
          {items.map((item, i) =>
            item ? (
              <DropdownMenu.Item
                key={i}
                className={"menu-item " + (item.danger ? "danger" : "")}
                disabled={item.disabled}
                onSelect={item.action}
              >
                {item.label}
              </DropdownMenu.Item>
            ) : (
              <DropdownMenu.Separator key={i} className="menu-separator" />
            ),
          )}
        </DropdownMenu.Content>
      </DropdownMenu.Portal>
    </DropdownMenu.Root>
  );
}
