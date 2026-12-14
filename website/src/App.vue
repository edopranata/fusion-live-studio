<script setup>
import { repoUrl, useI18n } from './i18n.js'
import FeatureGroup from './components/FeatureGroup.vue'
import screenshot from './assets/screenshot.png'

const { t, toggleLanguage } = useI18n()
const releases = `${repoUrl}/releases/latest`
const buildGuide = `${repoUrl}/blob/main/docs/BUILD_GUIDE.md`
const thirdParty = `${repoUrl}/blob/main/THIRD_PARTY.md`
const license = `${repoUrl}/blob/main/LICENSE`
</script>

<template>
  <header class="topbar">
    <div class="wrap topbar__inner">
      <a class="wordmark" href="#top">Fusion Live Studio</a>
      <nav class="nav">
        <a href="#features">{{ t.nav.features }}</a>
        <a href="#download">{{ t.nav.download }}</a>
        <a href="#source">{{ t.nav.source }}</a>
        <a :href="repoUrl" rel="noopener">{{ t.nav.github }}</a>
        <button class="lang" type="button" @click="toggleLanguage">{{ t.language }}</button>
      </nav>
    </div>
  </header>

  <main id="top">
    <section class="hero wrap">
      <p class="eyebrow">{{ t.hero.eyebrow }}</p>
      <h1>{{ t.hero.title }}</h1>
      <p class="lead">{{ t.hero.lead }}</p>
      <div class="actions">
        <a class="button button--primary" :href="releases" rel="noopener">{{ t.hero.download }}</a>
        <a class="button" :href="repoUrl" rel="noopener">{{ t.hero.github }}</a>
      </div>
      <p class="note">{{ t.hero.note }}</p>
      <figure class="shot">
        <img :src="screenshot" width="1600" height="900" :alt="t.hero.shotAlt" />
      </figure>
    </section>

    <section id="features" class="section wrap">
      <h2>{{ t.features.title }}</h2>
      <p class="section__lead">{{ t.features.lead }}</p>
      <div class="features">
        <FeatureGroup v-for="group in t.features.groups" :key="group.title" :group="group" />
      </div>
    </section>

    <section class="section wrap">
      <h2>{{ t.platforms.title }}</h2>
      <div class="platforms">
        <div v-for="platform in t.platforms.items" :key="platform.name" class="platform">
          <h3>{{ platform.name }}</h3>
          <p class="platform__state">{{ platform.state }}</p>
          <p>{{ platform.detail }}</p>
        </div>
      </div>
    </section>

    <section id="download" class="section wrap split">
      <div>
        <h2>{{ t.download.title }}</h2>
        <p class="section__lead">{{ t.download.lead }}</p>
        <a class="button button--primary" :href="releases" rel="noopener">{{ t.download.button }}</a>
      </div>
      <ul class="hints">
        <li>{{ t.download.firstOpen }}</li>
        <li>{{ t.download.ndi }}</li>
      </ul>
    </section>

    <section id="source" class="section wrap split">
      <div>
        <h2>{{ t.source.title }}</h2>
        <p class="section__lead">{{ t.source.lead }}</p>
        <a class="button" :href="buildGuide" rel="noopener">{{ t.source.guide }}</a>
      </div>
      <pre class="code"><code>cd apps/desktop
cmake --preset release
cmake --build --preset release
ctest --preset release</code></pre>
    </section>
  </main>

  <footer class="footer">
    <div class="wrap footer__inner">
      <p>{{ t.footer.license }} <a :href="license" rel="noopener">LICENSE</a></p>
      <p><a :href="thirdParty" rel="noopener">{{ t.footer.thirdParty }}</a></p>
      <p class="muted">{{ t.footer.trademark }}</p>
    </div>
  </footer>
</template>
