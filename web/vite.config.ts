import react from "@vitejs/plugin-react";
import { defineConfig } from "vitest/config";

export default defineConfig({
  plugins: [react()],
  build: {
    // The server embeds dist/ in its binary, so source maps would only add to its size.
    sourcemap: false,
    // Excalidraw is one large chunk and it loads its optional parts (Mermaid and others) lazily.
    chunkSizeWarningLimit: 2000,
  },
  server: {
    // `pnpm dev` talks to a server running on its default port, so the viewer works as it does when embedded.
    proxy: {
      "/board": { target: "http://localhost:8686", ws: true },
      "/frame.jpg": "http://localhost:8686",
      "/health": "http://localhost:8686",
    },
  },
  test: {
    include: ["src/**/*.test.ts"],
  },
});
