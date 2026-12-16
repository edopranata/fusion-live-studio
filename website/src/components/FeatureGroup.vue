<script setup>
defineProps({
  // { tone: 'green' | 'blue' | 'amber' | 'red' | 'violet', title, items: string[] }
  group: { type: Object, required: true },
})

// One line icon per tone (24 × 24, stroke): switching, inputs, sound, stream, safety.
const icons = {
  green: 'M4 6h7v12H4zM13 6h7v12h-7zM11 12h2',
  blue: 'M3 7h11v10H3zM14 10l7-3v10l-7-3',
  amber: 'M4 14v-4M8 18V6M12 15V9M16 20V4M20 14v-4',
  red: 'M12 12m-3 0a3 3 0 1 0 6 0a3 3 0 1 0 -6 0M6.3 6.3a8 8 0 0 0 0 11.4M17.7 6.3a8 8 0 0 1 0 11.4',
  violet: 'M12 3l7 3v6c0 4.5-3 7.5-7 9-4-1.5-7-4.5-7-9V6zM9 12l2 2 4-4',
}
</script>

<template>
  <article class="feature" :class="`feature--${group.tone}`">
    <div class="feature__icon" aria-hidden="true">
      <svg viewBox="0 0 24 24" width="22" height="22" fill="none" stroke="currentColor" stroke-width="1.8"
        stroke-linecap="round" stroke-linejoin="round"><path :d="icons[group.tone]" /></svg>
    </div>
    <h3>{{ group.title }}</h3>
    <ul>
      <li v-for="item in group.items" :key="item">{{ item }}</li>
    </ul>
  </article>
</template>
