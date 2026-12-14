// Texts of the site in English and Indonesian. Keep both languages in step: every key
// exists in both. The chosen language is remembered in the browser (localStorage).
import { computed, ref } from 'vue'

const messages = {
  en: {
    nav: { features: 'Features', download: 'Download', source: 'Build from source', github: 'GitHub' },
    hero: {
      eyebrow: 'Open source · GPL-3.0',
      title: 'Your whole live show in one application',
      lead: 'Switch cameras, videos, slides and graphics, mix the sound, stream to several platforms at once and record, on one computer.',
      download: 'Download for macOS',
      github: 'View on GitHub',
      note: 'Early release. macOS (Apple Silicon) package; Windows and Linux build from source.',
      shotAlt: 'The main window of Fusion Live Studio: Preview and Program monitors, transition controls, inputs and audio mixer',
    },
    features: {
      title: 'Everything a small production team needs',
      lead: 'Made for churches, schools, events, webinars and streamers who run a show with one or two people.',
      groups: [
        {
          tone: 'green',
          title: 'Switching',
          items: [
            'Preview and Program with CUT, AUTO and a T-bar',
            'Scenes with layers: picture-in-picture, chroma key, crop',
            'Eight overlay layers over Program',
            'Multiview and full-screen output on a second display',
          ],
        },
        {
          tone: 'blue',
          title: 'Inputs',
          items: [
            'USB and built-in cameras, capture devices, microphones',
            'IP cameras over RTSP with PTZ control (ONVIF)',
            'NDI sources in, Program out as NDI',
            'Video and sound files with play, loop and auto play on air',
            'Web pages, PDF and PowerPoint slides',
            'Text graphics: ticker, lower third, clock, countdown',
          ],
        },
        {
          tone: 'amber',
          title: 'Sound',
          items: [
            'Mixer with audio-follows-video, solo and buses',
            'Gate, EQ, compressor, pan and delay per channel',
            'Limiter on every bus, loudness meter (LUFS)',
            'Monitoring on headphones or speakers',
          ],
        },
        {
          tone: 'red',
          title: 'Stream and record',
          items: [
            'Up to five destinations at once: RTMP, RTMPS, SRT',
            'Automatic reconnection and live statistics',
            'Recording in MKV or MP4, one file per camera (ISO)',
            'Instant replay with slow motion, Program snapshots',
            'Hardware encoders where available',
          ],
        },
        {
          tone: 'violet',
          title: 'Show safety',
          items: [
            'Pre-flight check before going live',
            'Autosave and recovery after a crash',
            'Countdown to the start of the show',
            'Warnings when frames are lost',
            'Stream keys kept in the system keychain',
          ],
        },
      ],
    },
    platforms: {
      title: 'Platforms',
      items: [
        { name: 'macOS', state: 'Package', detail: 'Apple Silicon. Download the disk image.' },
        { name: 'Windows', state: 'Build from source', detail: 'Windows 10 and 11, x64. Built and tested in CI; installer planned.' },
        { name: 'Linux', state: 'Build from source', detail: 'Ubuntu 24.04. Built and tested in CI.' },
      ],
    },
    download: {
      title: 'Download',
      lead: 'Packages are published on the Releases page of the repository.',
      button: 'Latest release',
      firstOpen: 'First start on macOS: the package is not notarized yet, so macOS says it could not verify it. Click Done, then open System Settings › Privacy & Security and click Open Anyway.',
      ndi: 'NDI needs the free NDI runtime from ndi.video.',
    },
    source: {
      title: 'Build from source',
      lead: 'C++20, Qt 6 with QML, GStreamer and FFmpeg, built with CMake.',
      guide: 'Build guide',
    },
    footer: {
      license: 'Fusion Live Studio is free software under the GNU General Public License v3.0.',
      thirdParty: 'Third-party software and licenses',
      trademark: 'NDI® is a registered trademark of Vizrt NDI AB.',
    },
    language: 'Bahasa Indonesia',
  },
  id: {
    nav: { features: 'Fitur', download: 'Unduh', source: 'Build dari source', github: 'GitHub' },
    hero: {
      eyebrow: 'Open source · GPL-3.0',
      title: 'Seluruh siaran langsung Anda dalam satu aplikasi',
      lead: 'Ganti kamera, video, slide dan grafis, atur suara, streaming ke beberapa platform sekaligus dan rekam, cukup dari satu komputer.',
      download: 'Unduh untuk macOS',
      github: 'Lihat di GitHub',
      note: 'Rilis awal. Paket untuk macOS (Apple Silicon); Windows dan Linux di-build dari source.',
      shotAlt: 'Jendela utama Fusion Live Studio: monitor Preview dan Program, kontrol transisi, input dan audio mixer',
    },
    features: {
      title: 'Semua yang dibutuhkan tim produksi kecil',
      lead: 'Dibuat untuk gereja, sekolah, acara, webinar dan streamer yang menjalankan siaran dengan satu atau dua orang.',
      groups: [
        {
          tone: 'green',
          title: 'Switching',
          items: [
            'Preview dan Program dengan CUT, AUTO dan T-bar',
            'Scene berlapis: picture-in-picture, chroma key, crop',
            'Delapan layer overlay di atas Program',
            'Multiview dan output layar penuh di layar kedua',
          ],
        },
        {
          tone: 'blue',
          title: 'Input',
          items: [
            'Kamera USB dan bawaan, capture device, mikrofon',
            'Kamera IP lewat RTSP dengan kontrol PTZ (ONVIF)',
            'Sumber NDI masuk, Program keluar sebagai NDI',
            'File video dan suara dengan play, loop dan putar otomatis saat on air',
            'Halaman web, slide PDF dan PowerPoint',
            'Grafis teks: ticker, lower third, jam, hitung mundur',
          ],
        },
        {
          tone: 'amber',
          title: 'Suara',
          items: [
            'Mixer dengan audio-follows-video, solo dan bus',
            'Gate, EQ, compressor, pan dan delay per channel',
            'Limiter di setiap bus, meter loudness (LUFS)',
            'Monitoring lewat headphone atau speaker',
          ],
        },
        {
          tone: 'red',
          title: 'Streaming dan rekam',
          items: [
            'Sampai lima tujuan sekaligus: RTMP, RTMPS, SRT',
            'Sambung ulang otomatis dan statistik langsung',
            'Rekam ke MKV atau MP4, satu file per kamera (ISO)',
            'Instant replay dengan slow motion, snapshot Program',
            'Encoder hardware bila tersedia',
          ],
        },
        {
          tone: 'violet',
          title: 'Keamanan siaran',
          items: [
            'Pemeriksaan sebelum on air (pre-flight)',
            'Simpan otomatis dan pemulihan setelah crash',
            'Hitung mundur ke awal acara',
            'Peringatan bila ada frame yang hilang',
            'Stream key disimpan di keychain sistem',
          ],
        },
      ],
    },
    platforms: {
      title: 'Platform',
      items: [
        { name: 'macOS', state: 'Paket', detail: 'Apple Silicon. Unduh disk image-nya.' },
        { name: 'Windows', state: 'Build dari source', detail: 'Windows 10 dan 11, x64. Di-build dan diuji di CI; installer direncanakan.' },
        { name: 'Linux', state: 'Build dari source', detail: 'Ubuntu 24.04. Di-build dan diuji di CI.' },
      ],
    },
    download: {
      title: 'Unduh',
      lead: 'Paket diterbitkan di halaman Releases repository.',
      button: 'Rilis terbaru',
      firstOpen: 'Pertama kali dibuka di macOS: paket belum dinotarisasi, jadi macOS menyatakan tidak bisa memverifikasinya. Klik Done, lalu buka System Settings › Privacy & Security dan klik Open Anyway.',
      ndi: 'NDI membutuhkan NDI runtime gratis dari ndi.video.',
    },
    source: {
      title: 'Build dari source',
      lead: 'C++20, Qt 6 dengan QML, GStreamer dan FFmpeg, di-build dengan CMake.',
      guide: 'Panduan build',
    },
    footer: {
      license: 'Fusion Live Studio adalah perangkat lunak bebas dengan lisensi GNU General Public License v3.0.',
      thirdParty: 'Perangkat lunak pihak ketiga dan lisensinya',
      trademark: 'NDI® adalah merek dagang terdaftar milik Vizrt NDI AB.',
    },
    language: 'English',
  },
}

function initialLanguage() {
  const saved = localStorage.getItem('language')
  if (saved === 'en' || saved === 'id') return saved
  return (navigator.language || '').toLowerCase().startsWith('id') ? 'id' : 'en'
}

const language = ref(initialLanguage())

export function useI18n() {
  const t = computed(() => messages[language.value])
  function toggleLanguage() {
    language.value = language.value === 'en' ? 'id' : 'en'
    localStorage.setItem('language', language.value)
    document.documentElement.lang = language.value
  }
  document.documentElement.lang = language.value
  return { t, language, toggleLanguage }
}

// The repository the site belongs to: set by the Pages workflow (VITE_REPO_URL =
// https://github.com/<owner>/<repository>), so no account name is written here.
export const repoUrl = import.meta.env.VITE_REPO_URL || 'https://github.com'
