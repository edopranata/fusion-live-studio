import { defineConfig } from 'vite'
import vue from '@vitejs/plugin-vue'

// base './': the site works under any path (GitHub Pages serves it at /<repository>/).
export default defineConfig({
  base: './',
  plugins: [vue()],
})
