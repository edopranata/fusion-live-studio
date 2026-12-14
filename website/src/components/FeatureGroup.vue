<script setup>
defineProps({
  // { tone: 'green' | 'blue' | 'amber' | 'red' | 'violet', title, items: string[] }
  group: { type: Object, required: true },
})
</script>

<template>
  <article class="feature" :class="`feature--${group.tone}`">
    <h3>{{ group.title }}</h3>
    <ul>
      <li v-for="item in group.items" :key="item">{{ item }}</li>
    </ul>
  </article>
</template>
