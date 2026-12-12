import { execFileSync } from "node:child_process";
import { join } from "node:path";
import { defineConfig } from "vite";
export default defineConfig({
  base: "./",
  build: {
    target: "es2022", outDir: "dist", emptyOutDir: true,
    rollupOptions: { input: { index: "index.html", mouse: "mouse.html" } },
  },
  plugins: [{
    name: "winforms-caption",
    apply: "build",
    writeBundle({ dir }) {
      if (process.platform !== "win32") return;
      const compiler = join(process.env.SystemRoot, "Microsoft.NET", "Framework64", "v4.0.30319", "csc.exe");
      execFileSync(compiler, [
        "/nologo", "/target:library", "/optimize+", "/reference:System.Windows.Forms.dll",
        "/reference:System.Drawing.dll", "/out:" + join(dir, "IntegratedCaption.dll"), "IntegratedCaption.cs",
      ], { stdio: "inherit", windowsHide: true });
    },
  }],
  server: { host: "127.0.0.1" },
});
