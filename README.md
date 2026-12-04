# Central de Cabine

[![Release](https://img.shields.io/badge/release-v0.8.2--beta-orange.svg)](https://github.com/centraldegabine-dotcom/centraldegabine/releases/latest)
[![Platform](https://img.shields.io/badge/Windows-10%2F11%20x64-lightgrey.svg)](#-requirements)
[![ATS](https://img.shields.io/badge/American%20Truck%20Simulator-1.62-blue.svg)](https://store.steampowered.com/app/270880/American_Truck_Simulator/)
[![ETS2](https://img.shields.io/badge/Euro%20Truck%20Simulator%202-1.62-blue.svg)](https://store.steampowered.com/app/227300/Euro_Truck_Simulator_2/)
[![UI](https://img.shields.io/badge/UI-English%20%7C%20Portugu%C3%AAs-green.svg)](#-português)

A **CarPlay / Android Auto-style head unit** for **American Truck Simulator** and **Euro Truck Simulator 2** that runs **on the truck's own in-cab screen** – navigation with roundabouts, Spotify, YouTube, radio and your Android phone's apps, right on the dashboard.

It also runs as a Windows app (second monitor or on top of the game) and on any tablet or phone on your Wi-Fi.

> 🚧 **Beta** – under active testing. Independent fan project, not affiliated with SCS Software.

<table>
  <tr>
    <td><img src="docs/imagens/central-painel-youtube-consumo.png" alt="Central de Cabine split screen: dashboard, a YouTube video and fuel use"></td>
    <td><img src="docs/imagens/central-spotify.png" alt="Central de Cabine Spotify screen with a public playlist"></td>
  </tr>
  <tr>
    <td align="center"><em>Split screen: dashboard, YouTube and fuel use</em></td>
    <td align="center"><em>Spotify</em></td>
  </tr>
  <tr>
    <td><img src="docs/imagens/central-viagem-consumo.png" alt="Central de Cabine split screen: trip computer and fuel use side by side"></td>
    <td><img src="docs/imagens/central-painel.png" alt="Central de Cabine dashboard: speed, gear, rpm, fuel, AdBlue, temperatures and damage"></td>
  </tr>
  <tr>
    <td align="center"><em>Trip computer and fuel use</em></td>
    <td align="center"><em>Dashboard</em></td>
  </tr>
</table>
<p align="center"><sub>Demo data, UI in Portuguese. Video: official ATS trailer by SCS Software; playlist: Spotify's public Top 50 – Brazil.</sub></p>

**[⬇️ Download the latest release](https://github.com/centraldegabine-dotcom/centraldegabine/releases)** · [Split screen](#-coming-next-split-screen) · [What's new](#-whats-new-in-082) · [Features](#-features) · [Install](#-installation) · [Keys](#%EF%B8%8F-keys) · [Português](#-português)

---

## 🧩 Coming next: split screen

Already in the code, coming in the next release:

- **Up to three apps at once** on the dashboard: one big side and two on the side – for example **GPS** big, **YouTube** next to it and **fuel use** below.
- **Pick what goes where** – GPS, YouTube, Music (Spotify / Apple Music), Fuel use, Dashboard, Trip, Radio, Phone, Truck or Alerts. Picking an app that's already on another side swaps the two.
- **Resize** by dragging the divider (double-click puts it back in the middle), or with ready-made sizes (half, 60/40, 70/30) – handy in the cab, where screen mode only sends taps.
- New compact **Fuel use** panel: tank, range, average consumption, fuel used this delivery, diesel to the destination and eco score. It adapts to the size of its side.
- The in-cab screen follows the choice made on the PC. YouTube and Spotify / Apple Music take turns (one web page at a time in the cab).

---

## 🆕 What's new in 0.8.2

- **Destination search on the map:** type a city, a company or "fuel stop" and pick it; the Central routes there and shows the turn card. A fuel-pump button goes straight to the nearest station. Typing on the PC mirrors to the cab screen.
- **Cancel a destination:** the "Route to X" notice has a **Cancel route** button, and there is an **✕** next to the search — nobody is forced to go anywhere.
- **Low fuel:** the warning now offers **Go to the nearest fuel stop** (only if you tap it).
- A small top/bottom breather on the cab page so the top card and the footer don't get clipped.

## 🆕 What's new in 0.8.1

- **Deliveries are recognised again.** The plugin read a field the job config doesn't have, so the card always said "No delivery" and no turn was ever computed. Fixed.
- **Calibration that works:** the grid numbers are readable (they were mirrored), "Which screen" now lists the truck's own screens (panel, full screen, accessory), and the line is written for the right truck key.
- **No more duplicate/dark truck screens:** the Bronco/F-150 strip and the Western Star 5700XE displays are no longer taken over by the phone accessory, and the 5700XE full screen uses the visible band.
- **F8** works with the Central on top, and the log now says why the extra screen didn't appear.
- **Voice and alerts** are back on time (the UI no longer stops rendering when hidden).
- **Currency** follows the game (USD in ATS, EUR in ETS2), with a manual override in Settings → Trip.
- **New name: Central de Cabine.** Same app, same mod, same folders: the cab mod stays enabled and nothing needs reinstalling in the profile - only the display name changed, and the old shortcuts are removed on update.
- **Update notice.** Once at startup (and on **Settings → Installation → Check for updates**) the Central checks for a newer release and shows a tray balloon plus a download chip. It only tells you - downloading and installing stay in your hands.
- New mod icon and installer art with the new name.
- **Roundabouts** in ATS and ETS2, read from the game's own junctions, with voice ("at the roundabout, take the exit on the right").
- **Route along the real road** curves, and **no more false turns** on bends; forks and exits are "keep left/right".
- Steady map zoom (city / road / highway) and a smaller next-turn card that doesn't cover the map.
- **Spotify** with big previous / play / next buttons; the equalizer no longer switches itself off.
- **Phone apps**: scroll with the wheel or by dragging, sound on the PC, QR code big in the middle of the game.
- **DAF XF/XG 2021, DAF XD, Renault E-Tech T**: the Central covers the whole infotainment screen.
- After updating, run **Settings → Navigation → Generate map** once (roundabouts need the new map format).

---

## ✨ Features

### 🖥️ In the cab
- Draws the head unit **directly on the dashboard screen** of the truck you are driving (DirectX 11).
- **Every stock ATS and ETS2 truck**: each truck's screen area comes from the game's own definitions, so it fits the Cascadia's wide screen as well as the Peterbilt's small one.
- **Whole infotainment screen** on the new-layout trucks (Volvo FH 2021/2024, Scania 2016+, DAF 2021/XD, Renault T / E-Tech T, MAN TGX 2020, Iveco S-Way, Kenworth T680 2022, Volvo VNL 2025, Cascadia, Western Star 57X/5700XE) and the **Ford F-150 / Bronco** (Road Trip DLC), while the instrument cluster stays original.
- **Extra screen** you place anywhere in the cab (`F8` / `F9`) – size, turn, tilt and distance, saved per truck.
- **Phone holder / portable navigator** accessory as a second screen (map on one, music on the other).
- **Screen mode** (`Insert`): the mouse becomes a cursor on the screen – click, drag, mouse wheel, and type with your PC keyboard (the truck doesn't receive the keys). **Enlarge** shows the page big in the middle of the game.
- Brightness follows day/night in the game; adjustable text size; calibration assistant for modded trucks.

### 🗺️ Navigation
- **Central map** – generated once on *your* PC from *your* game, encrypted and locked to that PC. Route to the delivery drawn along the real road curves, next turn, distance and arrival time.
- **Roundabouts** recognized from the game's own junctions (ATS and ETS2): "at the roundabout, take the exit on the right / go straight / left / U-turn".
- Real turns only: a bend in the road with a side street is not announced; forks and highway exits are "keep left/right".
- **Game map** – the route the game's own GPS draws, shown inside the Central (nothing is read from the game files).
- **Map mods (RBR and others):** when the truck drives where the Central map has no road, it switches to the game map by itself, and back again on a road it knows.
- Voice prompts for turns and speed limits, over-limit beep. Map zoom in three steady steps (city, road, highway).
- Warnings: fuel won't make it, you'll need to sleep first, delivery will be late, weigh station or toll ahead, crash or cargo damage.
- **Trip planner** with rest stops, fuel and parking on the map.

### 🎵 Media
- **Spotify**: official login page (your password never touches the Central), playlists, liked songs, podcasts, shuffle/repeat and "+ queue". Premium plays directly; free accounts play through the Spotify app.
- **The real Spotify web player** inside the Central (also on the in-cab screen): your library, search and playlists, with the Central's equalizer and big previous / play / next buttons. Type with the PC keyboard by tapping a field (Esc gives the keys back to the truck).
- **Apple Music** in the same place: switch the player to the official Apple Music web player (music.apple.com, sign in on Apple's own page) – same big buttons and equalizer. The Apple Music app for Windows also shows in "Now playing".
- **YouTube** through your phone or the PC, with an on-screen keyboard or the PC keyboard; pop-up ads and ad redirects are blocked.
- **Equalizer** (10 bands, bass, treble, loudness, cabin sound, balance, presets) for the radios, YouTube, Spotify and Apple Music played in the Central.
- **3D cab sound:** virtual speakers in the doors and the sleeper, with a short cab echo; turn your head in the game and the sound stays where the speakers are.
- **Internet radios** plus the game's own list.
- The Central's own music can follow the speed and duck when the voice speaks. The Spotify app on your PC is left alone: the Central plays and controls only its built-in player.
- YouTube from your phone or from the PC – one tap on the YouTube screen switches between them.

### 📱 Your Android phone
- Your phone's apps on the dashboard (WhatsApp, Waze, Spotify, calls...) via [scrcpy](https://github.com/Genymobile/scrcpy), on a separate virtual screen so the phone stays free.
- **USB or Wi-Fi** (QR code or pairing code), reconnects automatically. In the cab the QR opens big in the middle of the game so the phone can read it.
- Tap, mouse wheel and drag work on the phone's apps (YouTube, lists...); app sound plays on the PC and stays on the phone.
- Messages and calls on screen, optionally read aloud.

### 🧰 More
- 🧩 **Split screen** (next release): up to three apps side by side, each the size you want.
- 🎨 CarPlay-style look: glass cards, rounded dock, quick shortcuts; light and dark themes (automatic with day/night and headlights).
- 🎙️ **Voice commands**: "next song", "open the map", "search on YouTube"...
- 🛠️ Maintenance tracker, trip and income stats.
- 🧾 **Diagnostic report**: one click collects the logs into a Desktop folder (no logins or passwords, and no YouTube searches, phone address, phone app list or saved playlists).
- 🛡️ **TruckersMP-safe**: when TruckersMP is running, the in-cab screen stays off and doesn't touch the game's rendering.

---

## 📋 Requirements

- Windows 10 / 11, 64-bit
- American Truck Simulator or Euro Truck Simulator 2 **1.62** (Steam), including the new-layout trucks (the instrument cluster keeps its original display).
- [Microsoft Edge WebView2 Runtime](https://developer.microsoft.com/microsoft-edge/webview2/) (already in Windows 11)
- *Optional:* an Android 10+ phone with USB debugging (Android 11+ for Wi-Fi)
- *Optional:* ~16 GB of RAM to generate the full map

---

## 🚀 Installation

1. Close the game.
2. Download **`CentralATS-Setup.exe`** from [Releases](https://github.com/centraldegabine-dotcom/centraldegabine/releases) and open it.
   A regular setup wizard (no command window, no admin rights) finds ATS/ETS2 in your Steam libraries, lets you pick the games, installs the plugins, the mod and the app, and opens the Central. Uninstall it from Windows **Settings → Apps**.
   > Windows SmartScreen may say the file isn't recognized (the installer isn't signed yet): **More info → Run anyway**. If nothing opens at all, **Smart App Control** is on (clean Windows 11 installs only) and it silently blocks unsigned apps: turn it off in Windows Security → App & browser control → Smart App Control. It accepts no exclusions and cannot be turned back on without reinstalling Windows. The project is free and ships unsigned.
3. In the game's **Mod Manager**, enable **"Central de Cabine – tela da cabine"**.
4. Start the game. The first time it warns about *Advanced SDK features* – click **OK** (normal for telemetry plugins).
5. Get in the truck: the dashboard screen shows the Central.

**After a game update** (or for a game outside Steam): **Settings → Installation** shows each game found – version, plugins, mod, mod enabled – and installs or updates with one click. The Central also warns you when a game is out of date.

**Updates:** the Central checks for a newer version once at startup (and on **Settings → Installation → Check for updates**) and shows a tray balloon plus a download chip. It never installs anything by itself. The check reads a public `versao.json` (`version`, `url`, `notes`); if the repository is private, point `central_ats_update.ini` next to the exe at a public mirror (`url=...`), or set `ativo=0` to turn it off.

**Full map:** Settings → Navigation → **Generate map** (about 3 minutes; each game has its own map, generated while that game was the last one played). If Node.js isn't installed, the Central downloads the official build from nodejs.org just for this (checked by SHA-256, nothing installed in Windows). Run it again after a game update, a new map DLC, or when updating from 0.6 (roundabouts need the new format). Until then, the Central shows the game's own GPS map.

## ⌨️ Keys

| Key | Action |
| :--- | :--- |
| `Insert` | Screen mode on the dashboard → again: on the phone holder (if any) → again: off |
| `Esc` | Leave screen mode |
| `F8` | Extra screen on / off |
| `F9` | Place the extra screen: `A`/`D` turn · `W`/`S` tilt · `Q`/`E` closer/farther · wheel = size · `Enter` save · `Esc` cancel · `Alt+Q` default spot |
| `Ctrl + 1` | Show / hide the Central on top of the game |

---

## 🔒 Privacy & game data

- **No game or DLC files are shipped or uploaded.** The full map is generated on each player's PC from their own game and stored **encrypted and locked to that PC** – only the app opens it, in memory. Copied to another PC, it doesn't open. It never goes into the package or this repository.
- The Central sends **nothing to SCS** or to any server of its own. It only talks to the services you log into (Spotify, YouTube) and to your own phone.
- Game data comes from the **official SCS Telemetry SDK**.
- Another PC can't reach your phone: Android asks for permission on the phone itself.
- **Logins stay on each PC.** Spotify, Apple Music and YouTube sessions live in `%LOCALAPPDATA%\CentralATS`, the phone pairing in Windows' own `.android` folder. None of it is in the installer or this repository: whoever downloads the Central starts with no logins.

---

## 🛠️ Building from source

**Prerequisites:** Visual Studio Build Tools 2026 (C++), CMake, Node.js (builds the `.scs` mod), [Inno Setup 6](https://jrsoftware.org/isinfo.php) (builds the installer; `winget install JRSoftware.InnoSetup`).

**Dependencies** (not in the repository) – put them in `nativo/deps/`:

| Dependency | Where |
| :--- | :--- |
| SCS Telemetry SDK (SCS Software) | `nativo/deps/scs_sdk/` (so that `scs_sdk/include/` exists) |
| Microsoft.Web.WebView2 `1.0.4314.35` (NuGet – the `.nupkg` is a zip) | `nativo/deps/webview2/` |

**Build:** `nativo\compilar.bat` → ready-to-install folder in `dist\` and `release\CentralATS-Setup.exe` (Inno Setup wizard from `nativo\setup\CentralATS.iss`; without Inno Setup it falls back to the old IExpress package). The app icon and the installer images come from `nativo\app\gerar_icone_app.ps1`. The build folder lives in `%TEMP%\cats-build` to avoid Windows' long-path limit. The update check reads `versao.json` (root of the repo): bump `version` (and set `url`/`notes`) when releasing, since that is what `main.cpp`'s `kVersion` is compared against.



**Tests** (`nativo/tests/`, no game needed). Set `CENTRAL_ATS_SCREEN_LOG` to a temp file so they don't overwrite the game's log.

| Test | Checks |
| :--- | :--- |
| `screen_test` | Draws on the GPS, survives the game recreating its screens, releases them cleanly |
| `overlay_test` | Overlay on top of the game image |
| `gmap_test` | The "game map" arrives upright with the right colors |
| `plugin_test`, `lan_test` | Telemetry plugin and the Wi-Fi tablet server |
| `setup_test` | Finds the installed games and their state (read-only) |
| `maplock_test` | Map lock round-trip, tamper detection, portable Node.js download |
| `update_test` | Version comparison; `--check` reads a real `versao.json` (needs `central_ats_update.ini` next to it) |

### Repository structure

```text
central-ats/
├── public/          # The UI (HTML/CSS/JS) – the same pages on the PC, in the cab and on a tablet
└── nativo/
    ├── app/         # CentralATS.exe – Windows app (WebView2): install panel, map lock, phone, voice...
    ├── plugin/      # central_ats_plugin.dll – SCS Telemetry SDK plugin
    ├── screen/      # central_ats_screen.dll – draws the Central in the cab (D3D11) + screen areas (.ini)
    ├── shared/      # Shared-memory layouts between game, DLLs and app
    ├── mapa/        # Map generator bundled with the package (TruckSim Maps + Central export)
    ├── mod/         # Builds central_ats_tela.scs (the in-cab screen mod)
    ├── setup/       # Builds CentralATS-Setup.exe
    ├── tests/
    ├── compilar.bat # Build + package
    └── instalar.ps1 # Installer used by the package
```

---

## 🗺️ Roadmap

- [x] One-file installer and in-app install/update panel
- [x] Extra screen placed anywhere in the cab
- [x] Full map without installing Node.js
- [x] Euro Truck Simulator 2 (cab screens and the map of Europe)
- [x] Roundabouts and road-following route
- [x] Real Spotify web player and phone app scrolling
- [x] Split screen with up to three resizable apps (next release)
- [ ] The game's own speed widget still shows on old trucks with the classic GPS (Volvo FH 2012...)
- [ ] Automatic updates
- [ ] Info screens on the dashboard (job, speed limit / compass, radio / clock)
- [ ] ProMods and map mods in the Central map
- [ ] Voice prompts and commands in English
- [ ] Choose an open-source license

## ❤️ Support the project

Central de Cabine is free and made in my spare time. If it makes your trips better, you can support it on **[GitHub Sponsors](https://github.com/sponsors/centraldegabine-dotcom)** – monthly or one-time, any amount, by card from any country. Thank you!

## 📬 Contact

**[centraldegabine@gmail.com](mailto:centraldegabine@gmail.com)** · [Issues](https://github.com/centraldegabine-dotcom/centraldegabine/issues) · [Releases](https://github.com/centraldegabine-dotcom/centraldegabine/releases)

## 📜 License

**Not decided yet** – all rights reserved for now.

The map generator bundles [TruckSim Maps](https://github.com/truckermudgeon/maps) (GPL-3.0) as a separate program in `mapa\`, with its license (`LICENSE-TruckSim-Maps.txt`); its source is at that link and the bundling script is `nativo/mapa/empacotar.bat`. Phone mirroring uses [scrcpy](https://github.com/Genymobile/scrcpy) (Apache-2.0).

---

## 🇧🇷 Português

Central multimídia estilo CarPlay / Android Auto para o **American Truck Simulator** e o **Euro Truck Simulator 2**, **na tela do painel dentro da cabine**: mapa com rota, rotatórias e avisos de voz, Spotify, YouTube, rádios e os apps do seu Android. Também funciona como app no Windows e no tablet pelo Wi-Fi.

<table>
  <tr>
    <td><img src="docs/imagens/central-painel-youtube-consumo.png" alt="Tela dividida da Central de Cabine: painel, um vídeo do YouTube e o consumo"></td>
    <td><img src="docs/imagens/central-spotify.png" alt="Tela do Spotify na Central de Cabine com uma playlist pública"></td>
  </tr>
  <tr>
    <td align="center"><em>Tela dividida: painel, YouTube e consumo</em></td>
    <td align="center"><em>Spotify</em></td>
  </tr>
  <tr>
    <td><img src="docs/imagens/central-viagem-consumo.png" alt="Tela dividida da Central de Cabine: computador de bordo e consumo lado a lado"></td>
    <td><img src="docs/imagens/central-painel.png" alt="Painel da Central de Cabine: velocidade, marcha, giro, combustível, AdBlue, temperaturas e danos"></td>
  </tr>
  <tr>
    <td align="center"><em>Computador de bordo e consumo</em></td>
    <td align="center"><em>Painel</em></td>
  </tr>
</table>
<p align="center"><sub>Dados de demonstração. Vídeo: trailer oficial do ATS (SCS Software); playlist: Top 50 – Brasil, pública do Spotify.</sub></p>


**Novidades da 0.8.1:** nome novo (Central de Cabine) e aviso de atualização · entregas reconhecidas de novo · calibração que funciona · moeda do jogo (USD/EUR) · rotatórias no ATS e no ETS2 (pelos cruzamentos do próprio jogo) · rota seguindo as curvas da estrada · sem aviso de curva falsa · zoom do mapa estável · Spotify com botões grandes e equalizador consertado · rolagem e som dos apps do celular · QR grande no meio do jogo · DAF 2021/XD e Renault E-Tech T na tela inteira.

**Vem na próxima versão – tela dividida:** até três apps ao mesmo tempo (ex.: GPS grande, YouTube do lado e o consumo embaixo). Você escolhe o que fica em cada lado e muda o tamanho arrastando a divisória ou com tamanhos prontos (metade, 60/40, 70/30), que funcionam também tocando na tela da cabine. Painel novo de **Consumo**: tanque, autonomia, consumo médio, gasto na entrega, diesel até o destino e nota econômica.

- **Instalar:** feche o jogo, baixe e abra o **`CentralATS-Setup.exe`** ([Releases](https://github.com/centraldegabine-dotcom/centraldegabine/releases)), ative o mod "Central de Cabine – tela da cabine" no Gerenciador de Mods e entre no caminhão. Se o Windows avisar (SmartScreen): **Mais informações → Executar assim mesmo**.
- **Depois de atualizar o jogo:** Ajustes → **Instalação** atualiza com um clique.
- **Teclas:** `Insert` modo tela (de novo: celular do suporte; de novo: desliga) · `F8` tela extra · `F9` posicionar a tela extra · `Ctrl+1` Central por cima do jogo.
- **Tela inteira:** nos caminhões de painel novo (Volvo FH 2021/2024, Scania, DAF 2021/XD, Renault T, MAN TGX 2020, Iveco S-Way...) e no Ford F-150 / Bronco a Central ocupa a tela do carro toda; o painel de instrumentos continua original.
- **Mapa completo:** Ajustes → Navegação → Gerar mapa (cada jogo tem o seu; quem vem da 0.6 precisa gerar de novo para ter as rotatórias). Sem o Node.js, a Central baixa o oficial só para isso. O mapa é feito do **seu** jogo e fica cifrado e travado ao seu PC. Nunca vai no pacote.
- **Celular:** cabo USB ou Wi-Fi (QR ou código). Toque, rodinha e arrastar funcionam nos apps do celular.
- **Nada é enviado para a SCS.** Os dados do jogo vêm do SDK oficial de telemetria.
- **Logins ficam no seu PC:** Spotify, Apple Music, YouTube e o pareamento do celular nunca vão no instalador nem no repositório. Quem baixa começa sem login nenhum.
- Problema? Ajustes → Sistema → **Gerar relatório** (não leva senhas, logins, pesquisas do YouTube nem o endereço e os apps do celular).
- **Apoie a Central:** ela é gratuita e feita nas horas vagas. Se ela deixa suas viagens melhores, dá para apoiar pelo **[GitHub Sponsors](https://github.com/sponsors/centraldegabine-dotcom)** (mensal ou uma vez, qualquer valor, no cartão). Valeu!

---

## ⚖️ Disclaimer

*American Truck Simulator and Euro Truck Simulator 2 are trademarks of SCS Software. CarPlay, Apple Music, Android Auto, Spotify, YouTube and Android are trademarks of their respective owners. Central de Cabine is an independent fan project and is not affiliated with, endorsed by, or sponsored by any of them.*
