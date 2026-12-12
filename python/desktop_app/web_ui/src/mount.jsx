import React from "react";
import { createRoot } from "react-dom/client";
import "./styles/tokens.css";
import "./styles/base.css";
import "./styles/layout.css";
import "./styles/components.css";
import "./styles/theme-glass.css";
import { App } from "./App";

export function mount(props) {
  createRoot(document.getElementById("root")).render(<App {...props} />);
}
