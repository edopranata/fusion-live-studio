// Texts of the site in English and Indonesian. Keep both languages in step: every key
// exists in both. The chosen language is remembered in the browser (localStorage).
import { computed, ref } from 'vue'

const messages = {
  en: {
    nav: { features: 'Features', how: 'How it works', download: 'Download', source: 'Build from source', github: 'GitHub' },
    hero: {
      eyebrow: 'Open source · GPL-3.0',
      title: 'Your whole live show in one application',
      titleStart: 'Your whole',
      titleAccent: 'live show',
      titleEnd: 'in one application',
      lead: 'Switch cameras, videos, slides and graphics, mix the sound, stream to several platforms at once and record, on one computer.',
      download: 'Download',
      github: 'View on GitHub',
      note: 'Early release for macOS and Windows. Free for everyone, no account, no watermark.',
      chips: ['1080p60 Program', 'Up to 5 destinations', 'NDI in and out', 'Instant replay'],
      shotAlt: 'The main window of Fusion Live Studio: Preview and Program monitors, transition controls, inputs and audio mixer',
    },
    sources: {
      title: 'Bring in every source',
      items: ['USB cameras', 'IP cameras (RTSP)', 'PTZ (ONVIF)', 'NDI', 'Capture cards', 'Microphones', 'Video files', 'Pictures', 'Web pages', 'PDF', 'PowerPoint', 'Tickers', 'Lower thirds', 'Countdowns', 'Credits', 'Window capture', 'Image slideshows', 'Audio playlists', 'Audio visualizers', 'Remote guests'],
    },
    how: {
      title: 'From setup to on air in three steps',
      steps: [
        { title: 'Add your inputs', text: 'Cameras, IP cameras, videos, slides, web pages and text graphics, each one a tile you can preview.' },
        { title: 'Build the show', text: 'Put the next shot on Preview, take it with CUT, AUTO or the T-bar, and lay graphics over Program.' },
        { title: 'Go live and record', text: 'Stream to several platforms at once, record every camera, and replay the best moment.' },
      ],
    },
    stats: [
      { value: '8', label: 'overlay layers over Program' },
      { value: '5', label: 'stream destinations at once' },
      { value: '60', label: 'frames per second Program' },
      { value: '0', label: 'cost: free and open source' },
    ],
    features: {
      title: 'Everything a small production team needs',
      lead: 'Made for events, online classes, webinars and streamers who run a show with one or two people.',
      groups: [
        {
          tone: 'green',
          title: 'Switching',
          items: [
            'Preview and Program with CUT, AUTO and a T-bar',
            'Transitions: fade, fade through black, push, cover, uncover and zoom',
            'Scenes with layers: picture-in-picture, chroma key, crop',
            'Eight overlay layers over Program',
            'Multiview and full-screen output on a second display',
            'MIDI controller for CUT, AUTO, Preview and faders (macOS and Windows)',
          ],
        },
        {
          tone: 'blue',
          title: 'Inputs',
          items: [
            'USB and built-in cameras, capture devices, microphones',
            'One camera in several inputs, each with its own crop',
            'IP cameras over RTSP with PTZ control (ONVIF)',
            'NDI sources in, Program out as NDI',
            'Video and sound files with play, loop and auto play on air',
            'Web pages, PDF and PowerPoint slides',
            'Image slideshows with transitions, audio playlists with a picture of the sound',
            'Remote guests from a phone or computer on the local network, by a link or its QR code',
            'Text graphics: ticker, lower third, clock, countdown, rolling credits',
            'Windows of other apps, with their sound (macOS and Windows)',
          ],
        },
        {
          tone: 'amber',
          title: 'Sound',
          items: [
            'Mixer with audio-follows-video, solo and buses',
            'A dB field under every fader, peak-hold meters and clip lamps',
            'Gate, EQ, compressor, pan and delay per channel',
            'Limiter on every bus, loudness meter (LUFS)',
            'Monitoring on headphones or speakers',
            'Audio visualizer of a bus, also with a transparent background',
            'Master output to its own sound device',
            'Delay and sound offset per input to keep lips in sync',
            'Low-latency monitoring: about 35 ms, 15 ms with an ASIO sound card; exclusive outputs on Windows',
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
            'Program as a camera in Teams, Zoom and browsers (Windows 11)',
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
            'Warnings when a source fails or frames are lost',
            'Stream keys kept in the system keychain',
          ],
        },
      ],
    },
    platforms: {
      title: 'Platforms',
      items: [
        { name: 'macOS', state: 'Package', detail: 'Apple Silicon. Download the disk image.' },
        { name: 'Windows', state: 'Installer', detail: 'Windows 10 (1809) and 11, x64. Run the Setup file.' },
        { name: 'Linux', state: 'Build from source', detail: 'Ubuntu 24.04. Built and tested in CI.' },
      ],
    },
    download: {
      title: 'Download',
      lead: 'The macOS disk image and the Windows installer are on the Releases page of the repository.',
      button: 'Latest release',
      firstOpen: 'First start on macOS: the package is not notarized yet, so macOS says it could not verify it. Click Done, then open System Settings › Privacy & Security and click Open Anyway.',
      windows: 'First start on Windows: the installer is not signed yet, so SmartScreen may say it protected your PC. Click More info, then Run anyway.',
      ndi: 'NDI needs the free NDI runtime from ndi.video.',
    },
    source: {
      title: 'Build from source',
      lead: 'C++20, Qt 6 with QML, GStreamer and FFmpeg, built with CMake.',
      guide: 'Build guide',
      copy: 'Copy',
      copied: 'Copied',
    },
    cta: {
      title: 'Ready for your next show?',
      lead: 'Download Fusion Live Studio and run a rehearsal today.',
    },
    footer: {
      tagline: 'Live production, streaming and recording.',
      license: 'Fusion Live Studio is free software under the GNU General Public License v3.0.',
      thirdParty: 'Third-party software and licenses',
      trademark: 'NDI® is a registered trademark of Vizrt NDI AB.',
    },
    language: 'Bahasa Indonesia',
  },
  id: {
    nav: { features: 'Fitur', how: 'Cara kerja', download: 'Unduh', source: 'Build dari source', github: 'GitHub' },
    hero: {
      eyebrow: 'Open source · GPL-3.0',
      title: 'Seluruh siaran langsung Anda dalam satu aplikasi',
      titleStart: 'Seluruh',
      titleAccent: 'siaran langsung',
      titleEnd: 'Anda dalam satu aplikasi',
      lead: 'Ganti kamera, video, slide dan grafis, atur suara, streaming ke beberapa platform sekaligus dan rekam, cukup dari satu komputer.',
      download: 'Unduh',
      github: 'Lihat di GitHub',
      note: 'Rilis awal untuk macOS dan Windows. Gratis untuk semua, tanpa akun, tanpa watermark.',
      chips: ['Program 1080p60', 'Sampai 5 tujuan', 'NDI masuk dan keluar', 'Instant replay'],
      shotAlt: 'Jendela utama Fusion Live Studio: monitor Preview dan Program, kontrol transisi, input dan audio mixer',
    },
    sources: {
      title: 'Semua sumber bisa masuk',
      items: ['Kamera USB', 'Kamera IP (RTSP)', 'PTZ (ONVIF)', 'NDI', 'Capture card', 'Mikrofon', 'File video', 'Gambar', 'Halaman web', 'PDF', 'PowerPoint', 'Ticker', 'Lower third', 'Hitung mundur', 'Credits', 'Tangkapan jendela', 'Slideshow gambar', 'Playlist audio', 'Visualizer audio', 'Tamu jarak jauh'],
    },
    how: {
      title: 'Dari persiapan sampai on air dalam tiga langkah',
      steps: [
        { title: 'Tambahkan input', text: 'Kamera, kamera IP, video, slide, halaman web dan grafis teks, masing-masing menjadi tile yang bisa dilihat dulu.' },
        { title: 'Susun acaranya', text: 'Siapkan gambar berikutnya di Preview, naikkan dengan CUT, AUTO atau T-bar, dan tambahkan grafis di atas Program.' },
        { title: 'Siaran dan rekam', text: 'Streaming ke beberapa platform sekaligus, rekam setiap kamera, dan putar ulang momen terbaik.' },
      ],
    },
    stats: [
      { value: '8', label: 'layer overlay di atas Program' },
      { value: '5', label: 'tujuan streaming sekaligus' },
      { value: '60', label: 'frame per detik di Program' },
      { value: '0', label: 'biaya: gratis dan open source' },
    ],
    features: {
      title: 'Semua yang dibutuhkan tim produksi kecil',
      lead: 'Dibuat untuk acara, kelas online, webinar, dan streamer yang menjalankan siaran dengan satu atau dua orang.',
      groups: [
        {
          tone: 'green',
          title: 'Switching',
          items: [
            'Preview dan Program dengan CUT, AUTO dan T-bar',
            'Transisi: fade, fade lewat hitam, push, cover, uncover dan zoom',
            'Scene berlapis: picture-in-picture, chroma key, crop',
            'Delapan layer overlay di atas Program',
            'Multiview dan output layar penuh di layar kedua',
            'MIDI controller untuk CUT, AUTO, Preview dan fader (macOS dan Windows)',
          ],
        },
        {
          tone: 'blue',
          title: 'Input',
          items: [
            'Kamera USB dan bawaan, capture device, mikrofon',
            'Satu kamera untuk beberapa input, masing-masing dengan crop sendiri',
            'Kamera IP lewat RTSP dengan kontrol PTZ (ONVIF)',
            'Sumber NDI masuk, Program keluar sebagai NDI',
            'File video dan suara dengan play, loop dan putar otomatis saat on air',
            'Halaman web, slide PDF dan PowerPoint',
            'Slideshow gambar dengan transisi, playlist audio dengan gambar suara',
            'Tamu jarak jauh dari HP atau komputer di jaringan lokal, lewat link atau kode QR-nya',
            'Grafis teks: ticker, lower third, jam, hitung mundur, credits bergulir',
            'Jendela aplikasi lain, beserta suaranya (macOS dan Windows)',
          ],
        },
        {
          tone: 'amber',
          title: 'Suara',
          items: [
            'Mixer dengan audio-follows-video, solo dan bus',
            'Kolom dB di bawah setiap fader, meter dengan peak hold dan lampu clip',
            'Gate, EQ, compressor, pan dan delay per channel',
            'Limiter di setiap bus, meter loudness (LUFS)',
            'Monitoring lewat headphone atau speaker',
            'Visualizer audio dari sebuah bus, juga dengan latar transparan',
            'Master output ke perangkat suara tersendiri',
            'Delay dan geser suara per input agar gerak bibir pas',
            'Monitoring latensi rendah: sekitar 35 ms, 15 ms dengan sound card ASIO; output eksklusif di Windows',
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
            'Program sebagai kamera di Teams, Zoom dan browser (Windows 11)',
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
            'Peringatan bila sumber gagal atau ada frame yang hilang',
            'Stream key disimpan di keychain sistem',
          ],
        },
      ],
    },
    platforms: {
      title: 'Platform',
      items: [
        { name: 'macOS', state: 'Paket', detail: 'Apple Silicon. Unduh disk image-nya.' },
        { name: 'Windows', state: 'Installer', detail: 'Windows 10 (1809) dan 11, x64. Jalankan file Setup-nya.' },
        { name: 'Linux', state: 'Build dari source', detail: 'Ubuntu 24.04. Di-build dan diuji di CI.' },
      ],
    },
    download: {
      title: 'Unduh',
      lead: 'Disk image macOS dan installer Windows ada di halaman Releases repository.',
      button: 'Rilis terbaru',
      firstOpen: 'Pertama kali dibuka di macOS: paket belum dinotarisasi, jadi macOS menyatakan tidak bisa memverifikasinya. Klik Done, lalu buka System Settings › Privacy & Security dan klik Open Anyway.',
      windows: 'Pertama kali di Windows: installer belum ditandatangani digital, jadi SmartScreen mungkin menyatakan telah melindungi PC Anda. Klik More info, lalu Run anyway.',
      ndi: 'NDI membutuhkan NDI runtime gratis dari ndi.video.',
    },
    source: {
      title: 'Build dari source',
      lead: 'C++20, Qt 6 dengan QML, GStreamer dan FFmpeg, di-build dengan CMake.',
      guide: 'Panduan build',
      copy: 'Salin',
      copied: 'Tersalin',
    },
    cta: {
      title: 'Siap untuk acara berikutnya?',
      lead: 'Unduh Fusion Live Studio dan coba gladi hari ini.',
    },
    footer: {
      tagline: 'Produksi live, streaming dan rekaman.',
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
