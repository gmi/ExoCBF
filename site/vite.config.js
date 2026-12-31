import { defineConfig } from "vite";
import react from "@vitejs/plugin-react";
import tailwindcss from "@tailwindcss/vite";

export default defineConfig({
  base: "/ExoCBF/",
  plugins: [react(), tailwindcss()],
  build: { rollupOptions: { input: { home: "index.html", install: "install/index.html" } } },
});
