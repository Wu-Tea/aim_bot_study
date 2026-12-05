import React from "react";
import { createRoot } from "react-dom/client";
import "./styles/tokens.css";
import "./styles/base.css";
import "./styles/layout.css";
import "./styles/components.css";
import "./styles/theme-glass.css";
import "./styles/scenario.css";
import { App } from "./App";

createRoot(document.getElementById("root")).render(<App />);
