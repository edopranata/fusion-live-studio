<script setup>
import { ref } from 'vue'
import { repoUrl, useI18n } from './i18n.js'
import FeatureGroup from './components/FeatureGroup.vue'
import screenshot from './assets/screenshot.webp'
import logo from './assets/logo.svg'

const { t, toggleLanguage } = useI18n()
const releases = `${repoUrl}/releases/latest`
const buildGuide = `${repoUrl}/blob/main/docs/BUILD_GUIDE.md`
const thirdParty = `${repoUrl}/blob/main/THIRD_PARTY.md`
const license = `${repoUrl}/blob/main/LICENSE`

const buildCommands = `cd apps/desktop
cmake --preset release
cmake --build --preset release
ctest --preset release`

const copied = ref(false)
async function copyCommands() {
  try {
    await navigator.clipboard.writeText(buildCommands)
    copied.value = true
    setTimeout(() => (copied.value = false), 1600)
  } catch {
    // No clipboard access (e.g. not a secure context): the commands stay selectable.
  }
}
</script>

<template>
  <header class="topbar">
    <div class="wrap topbar__inner">
      <a class="brand" href="#top">
        <img :src="logo" width="30" height="30" alt="" />
        <span class="wordmark">Fusion Live Studio</span>
      </a>
      <nav class="nav">
        <a href="#how">{{ t.nav.how }}</a>
        <a href="#features">{{ t.nav.features }}</a>
        <a href="#download">{{ t.nav.download }}</a>
        <a href="#source">{{ t.nav.source }}</a>
        <a :href="repoUrl" rel="noopener">{{ t.nav.github }}</a>
        <button class="lang" type="button" @click="toggleLanguage">{{ t.language }}</button>
      </nav>
    </div>
  </header>

  <main id="top">
    <section class="hero">
      <div class="hero__glow" aria-hidden="true">
        <span class="blob blob--blue"></span>
        <span class="blob blob--red"></span>
        <span class="blob blob--green"></span>
      </div>
      <div class="hero__grid" aria-hidden="true"></div>

      <div class="wrap hero__inner">
        <img class="hero__logo" :src="logo" width="84" height="84" alt="Fusion Live Studio" />
        <p class="eyebrow"><span class="live-dot" aria-hidden="true"></span>{{ t.hero.eyebrow }}</p>
        <h1>
          {{ t.hero.titleStart }} <span class="accent">{{ t.hero.titleAccent }}</span> {{ t.hero.titleEnd }}
        </h1>
        <p class="lead">{{ t.hero.lead }}</p>
        <div class="actions">
          <a class="button button--primary" :href="releases" rel="noopener">
            <svg viewBox="0 0 24 24" width="18" height="18" fill="none" stroke="currentColor" stroke-width="2"
              stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="M12 4v11M7 10l5 5 5-5M5 20h14" /></svg>
            {{ t.hero.download }}
          </a>
          <a class="button" :href="repoUrl" rel="noopener">{{ t.hero.github }}</a>
        </div>
        <p class="note">{{ t.hero.note }}</p>

        <div class="stage">
          <figure class="shot">
            <div class="shot__bar" aria-hidden="true"><i></i><i></i><i></i></div>
            <img :src="screenshot" width="1600" height="900" :alt="t.hero.shotAlt" />
            <span class="shot__onair" aria-hidden="true"><span class="live-dot"></span>ON AIR</span>
          </figure>
          <ul class="chips" aria-hidden="true">
            <li v-for="(chip, i) in t.hero.chips" :key="chip" :class="`chip chip--${i}`">{{ chip }}</li>
          </ul>
        </div>
      </div>
    </section>

    <section class="sources" :aria-label="t.sources.title">
      <p class="sources__title">{{ t.sources.title }}</p>
      <div class="marquee">
        <ul class="marquee__track">
          <li v-for="(item, i) in [...t.sources.items, ...t.sources.items]" :key="i">{{ item }}</li>
        </ul>
      </div>
    </section>

    <section id="how" class="section wrap">
      <h2 v-reveal>{{ t.how.title }}</h2>
      <ol class="steps">
        <li v-for="(step, i) in t.how.steps" :key="step.title" v-reveal="i * 120" class="step">
          <span class="step__number">{{ i + 1 }}</span>
          <h3>{{ step.title }}</h3>
          <p>{{ step.text }}</p>
        </li>
      </ol>
    </section>

    <section class="stats wrap">
      <div v-for="(stat, i) in t.stats" :key="stat.label" v-reveal="i * 90" class="stat">
        <span class="stat__value">{{ stat.value }}</span>
        <span class="stat__label">{{ stat.label }}</span>
      </div>
    </section>

    <section id="features" class="section wrap">
      <h2 v-reveal>{{ t.features.title }}</h2>
      <p v-reveal="80" class="section__lead">{{ t.features.lead }}</p>
      <div class="features">
        <FeatureGroup v-for="(group, i) in t.features.groups" :key="group.title" v-reveal="(i % 3) * 110" :group="group" />
      </div>
    </section>

    <section class="section wrap">
      <h2 v-reveal>{{ t.platforms.title }}</h2>
      <div class="platforms">
        <div v-for="(platform, i) in t.platforms.items" :key="platform.name" v-reveal="i * 110" class="platform">
          <h3>{{ platform.name }}</h3>
          <p class="platform__state">{{ platform.state }}</p>
          <p>{{ platform.detail }}</p>
        </div>
      </div>
    </section>

    <section id="download" class="section wrap split">
      <div v-reveal>
        <h2>{{ t.download.title }}</h2>
        <p class="section__lead">{{ t.download.lead }}</p>
        <a class="button button--primary" :href="releases" rel="noopener">{{ t.download.button }}</a>
      </div>
      <ul class="hints">
        <li v-reveal="100">{{ t.download.firstOpen }}</li>
        <li v-reveal="150">{{ t.download.windows }}</li>
        <li v-reveal="200">{{ t.download.ndi }}</li>
      </ul>
    </section>

    <section id="source" class="section wrap split">
      <div v-reveal>
        <h2>{{ t.source.title }}</h2>
        <p class="section__lead">{{ t.source.lead }}</p>
        <a class="button" :href="buildGuide" rel="noopener">{{ t.source.guide }}</a>
      </div>
      <div v-reveal="120" class="code">
        <button class="code__copy" type="button" @click="copyCommands">{{ copied ? t.source.copied : t.source.copy }}</button>
        <pre><code>{{ buildCommands }}</code></pre>
      </div>
    </section>

    <section class="cta wrap" v-reveal>
      <img :src="logo" width="64" height="64" alt="" />
      <h2>{{ t.cta.title }}</h2>
      <p>{{ t.cta.lead }}</p>
      <a class="button button--primary" :href="releases" rel="noopener">{{ t.hero.download }}</a>
    </section>
  </main>

  <footer class="footer">
    <div class="wrap footer__inner">
      <div class="footer__brand">
        <img :src="logo" width="28" height="28" alt="" />
        <div>
          <strong>Fusion Live Studio</strong>
          <p>{{ t.footer.tagline }}</p>
        </div>
      </div>
      <div>
        <p>{{ t.footer.license }} <a :href="license" rel="noopener">LICENSE</a></p>
        <p><a :href="thirdParty" rel="noopener">{{ t.footer.thirdParty }}</a></p>
        <p class="muted">{{ t.footer.trademark }}</p>
      </div>
    </div>
  </footer>
</template>
