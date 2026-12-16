# SiegeThrowback Internal (C++20 / DirectX 11 / Dear ImGui)

Volledige C++20 internal herbouw van jouw **SiegeThrowback** WPF-menu (`DarkRedTheme`), inclusief alle 10 tabs, custom toggle-switches, section cards, RGBA color pickers met presets, profielbeheer én directe in-game rendering via `IDXGISwapChain::Present`.

## Wat er is veranderd t.o.v. de externe C#-versie
1. **Geen los overlay-venster meer (0 wobble & 0 zoom-lag):** ESP (2D/3D/Corner Boxes, Skeleton, Health bars, FOV-cirkel, Custom Crosshair) tekent nu rechtstreeks via `ImGui::GetBackgroundDrawList()` in dezelfde `Present`-call als het gamebeeld zelf.
2. **Exact hetzelfde DarkRedTheme design:** Alle kleuren (`#0D0F12`, `#13161B`, `#181C22`, `#222730`, `#2B313C`, `#D92638`, `#F03246`), de zijbalk met 10 navigatietabs, afgeronde section cards, pill toggle-switches en RGBA color pickers met kleurpresets zijn 1-op-1 nagebouwd.
3. **Internal Hooks voor geavanceerde functies:**
   - **Glow-module (`ApplyGlow`):** Schrijft rechtstreeks via pointers in het geheugen (met automatische backup/restore zodra je Glow uitzet).
   - **Silent Aim & Spinbot (Anti-Aim):** Gescheiden van je lokale render-camera zodat je eigen scherm niet meedraait.
   - **No Spread & Recoil Control:** Directe aanpassing van wapen-spread/recoil waarden in je lokale build.
   - **Third Person & Live FOV:** Directe camera-manipulatie en exacte `fovX`/`fovY` uitlezing zonder `GetAsyncKeyState`-schattingen.

## Snel starten in Visual Studio 2022
1. Open PowerShell in deze map en voer `./setup_deps.ps1` uit. Dit downloadt automatisch **Dear ImGui** en **MinHook** naar de map `ext/`.
2. Open `SiegeThrowbackInternal.sln` in Visual Studio 2022.
3. Kies bovenaan **Release | x64** en druk op **Ctrl + Shift + B** om `SiegeThrowbackInternal.dll` te compileren.
4. Pas in `src/offsets/offsets.h` de offsets aan voor jouw lokale throwback-versie.
5. Injecteer de `.dll` in je lokale gameproces:
   - **`INSERT`**: Menu openen / sluiten (blokkeert muis/toetsenbord naar de game zolang het menu open staat).
   - **`END`**: DLL netjes unloaden uit het proces.
