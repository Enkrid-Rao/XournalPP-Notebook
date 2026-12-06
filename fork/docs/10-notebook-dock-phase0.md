# P9 — standalone Notebook Dock + V2 appearance

Status: **implemented on `master`** (P9 commit, after `0d8e21a`). **P10 supersedes the tree model**: notebooks are now opened/recorded in a library (`notebooks.ini`) and the selected row is a 2 px strip with 36 px rows; see `11-notebook-library.md`. This document started as the
Phase 0 plan and now records the implementation, the measured results and the deviations from the plan.
The V1 mockups remain design-only; the shipped direction is V2 with the round-2 adjustments.

Baseline: `master` @ `0d8e21a` (P8 flat sidebar, A1 in-place autosave, A3 autosave modes).

Two deliverables are bundled here:

- **A. Structure** — move the notebook sidebar out of Xournal++'s built-in `Sidebar` into its own dock;
  `Ctrl+B` toggles only that dock; `F12` is freed from “Show Sidebar”; dock visibility/width live in
  `notebook-ui.ini`; the built-in Sidebar entry and left/right logic stay.
- **B. Appearance** — icons, typography, spacing, guide rails, hover/selected detail and colour hierarchy.
  Same information architecture (tree → search → outline → footer), no new pages/modes/sections.

---

## 0. Decisions requested before implementation

| # | Decision | Recommendation |
|---|---|---|
| D1 | Direction | **V2 (approved, round 2)** — 24 px soft colour tile per notebook/section row, 3 px selection strip, 9 % selected wash, H1/H2/H3 glyphs in the outline |
| D2 | Dock mounting | **One side-panel slot; dock takes precedence over the built-in Sidebar and the built-in Sidebar is recalled when the dock closes.** `Ctrl+B` writes only `notebook-ui.ini`, never `settings.xml` |
| D3 | Dock header | keep notebook title + collapse chevron; **add a 24 px “close dock” button** (dock chrome, visible in both V1/V2) |
| D4 | Section glyph | Fluent `Notebook Section` (tab); fallback `folder_16` if the tab reads too abstract after a week |
| D5 | Narrow dock (< 240 px) | second line keeps only `· <n> 页` (parent name dropped); no height change |
| D6 | View modes (F11 / F5) | the dock is the side panel: `Control::loadViewMode()` must route through a new `MainWindow::applySidePanelRequest(bool)`; when the dock is the active panel, the view-mode `showSidebar` flag shows/hides the **dock** temporarily without overwriting its persisted state; otherwise the built-in sidebar behaves exactly as today |

If any of D1–D5 is wrong, say so and I will re-cut the mockups before writing code.

---

## 1. What exists today (verified in this working tree)

| Fact | Evidence |
|---|---|
| The notebook sidebar is the **first tab** of the built-in Sidebar | `src/core/gui/sidebar/Sidebar.cpp:39-45` |
| The built-in sidebar lives in `main.glade` as `#sidebar` (tab strip + `sidebarContents`) and is packed into `#panelMainContents` (`GtkPaned`) | `ui/main.glade:206-300`; `MainWindow.cpp:70-73` |
| Show Sidebar is a stateful action `win.show-sidebar`, accel **F12** | `ui/mainmenubar.xml:209-213`; `ActionProperties.h` (`SHOW_SIDEBAR`) |
| Built-in sidebar width is persisted as `settings.xml sidebarWidth`; saved on hide/quit | `Settings.cpp:2077-2081`; `MainWindow.cpp:505-508`; `Control.cpp:340-353` |
| Left/right and paned packing logic (incl. GTK dead-region workaround) | `MainWindow.cpp:417-497`, `574-597` |
| `notebook-ui.ini` already exists next to `settings.xml`, currently only `[expanded]` | `SidebarNotebook.cpp:572-598`; `NotebookUiState.cpp` |
| Notebook CSS is scoped to `.lw-notebook`, provider attached to the dock root only | `SidebarNotebook.cpp:180-257`, `455-467` |
| Rows: folder/page 34 px, heading 30 px; page glyph is the stock `text-x-generic-symbolic`; page rows single-line | `SidebarNotebook.cpp:217, 243, 1106`; `NotebookRow.cpp` |
| Notebook `Ctrl+Alt+F` search accel is registered on the main window in `initUi` (window already exists) | `SidebarNotebook.cpp:370-377` |
| `Ctrl+B` is currently unused by the app; only the **TextEditor** consumes it while editing text | `ui/mainmenubar.xml` (no `Ctrl+b`); `TextEditorKeyBindings.h:131` |
| Icons are chosen by `IconNameHelper` from 4 theme dirs under `ui/iconsColor-*` / `ui/iconsLucide-*` | `IconNameHelper.cpp`; `MainWindow.cpp:231-262` |

---

## 2. Mockups

All mockups are 1:1 at **300 px** wide, rendered with `Segoe UI Variable Text`, `Microsoft YaHei UI`
fallback, and the exact Fluent SVG assets. The in-app composites paste the panel into a real
1280×1047 screenshot of this build (same pixel space, no scaling).

| File | What |
|---|---|
| [`compare-1x.png`](phase0/compare-1x.png) | current P8 (34 px rows) · V1 · V2, 1:1 |
| [`v1-light.png`](phase0/v1-light.png) | V1 light (2×) |
| [`v2-light.png`](phase0/v2-light.png) | V2 light (2×) |
| [`v1-dark.png`](phase0/v1-dark.png) | V1 dark (2×) |
| [`v2-dark.png`](phase0/v2-dark.png) | V2 dark (2×) |
| [`inapp-v1.png`](phase0/inapp-v1.png) | V1 in the real window |
| [`inapp-v2.png`](phase0/inapp-v2.png) | V2 in the real window |
| [`states.png`](phase0/states.png) | normal / hover / selected detail, V1 vs V2 |
| [`icon-set.png`](phase0/icon-set.png) | the 13 Fluent icons |
| [`variants-round2.png`](phase0/variants-round2.png) | round-2 colour and outline options (A-E / O1-O4) |
| [`v2-round2-abc.png`](phase0/v2-round2-abc.png) | round-2 panels: neutral vs wash vs H glyphs, 1:1 |
| [`v2-section-ab.png`](phase0/v2-section-ab.png) | section glyph A/B: Notebook Section vs Folder |

**Current P8 · V1 · V2 (1:1)**

![comparison](phase0/compare-1x.png)

**V1 light (2×)**

![V1 light](phase0/v1-light.png)

**V2 light (2×)**

![V2 light](phase0/v2-light.png)

**V1 dark (2×)**

![V1 dark](phase0/v1-dark.png)

**V2 dark (2×)**

![V2 dark](phase0/v2-dark.png)

**V1 in the real window**

![in-app V1](phase0/inapp-v1.png)

**V2 in the real window**

![in-app V2](phase0/inapp-v2.png)

**normal / hover / selected (V1 left, V2 right)**

![states](phase0/states.png)

**Icon set**

![icons](phase0/icon-set.png)

Demo data in the mockups is a real notebook tree (`D:\Temp\phase0-demo`), the same one used for the
screenshot: 汇编语言 › 第1章 汇编基础 › 1.1 寄存器 / 1.2 寻址方式, 第2章 指令系统 › 2.1 MOV 指令,
收件箱, 算法笔记, root page 总目录; 4 outline rows under ON THIS PAGE.

### 2.1 The two directions

**V1 — conservative.** Keep the P8 folder colour dots (10 px notebook / 8 px section). Upgrade only:
Fluent page/chevron/action icons, two-line page rows, 36/40 px rhythm, 24 px slots, 24 px indent,
1 px guide rails, refined typography and colour hierarchy. Selection keeps the P8 blue pill; the page
icon and the meta turn accent.

**V2 — richer OneNote feel (approved, round 2).** Add 16 px Fluent `Notebook` / `Notebook Section`
glyphs on a **24 px soft colour tile** (colour at 15 % over the panel in light, 24 % in dark; icon at full
colour). The 6 px dot of the first draft is gone: the tile is the colour area. Selection becomes a neutral
pill with a **9 % colour wash**, a **3 px** notebook-colour left strip and a filled page icon in the
section colour. The outline replaces the 1/2/3 circles with Fluent **H1/H2/H3** glyphs. No cards, no
shadows, no saturated blocks.

### 2.2 Metrics (both directions; exact CSS mockup values)

| Token | Value |
|---|---|
| Dock width | default **300**, clamp **200–640**, draggable via the pane separator |
| Panel background | inherited (transparent root); the mockup shows the app sidebar `#F6F5F4` / `#353535` |
| Header | **40** px, 8 px side padding; dot/icon 16 slot; title 13/600; two 24 px ghost buttons |
| Search | **32** px, radius **8**, margin 8; leading 16 px search icon; placeholder 12/400 |
| Section labels (NOTEBOOKS / ON THIS PAGE) | **11/600**, uppercase, letter-spacing .06em, colour `--faint`, padding 12/8/4 |
| Folder row | **36** px; pill radius **8**; inset 8 left/right (284 wide) |
| Page row | **40** px, **two lines**: title 13/600 (16 line) + meta 11/400 (16 line) muted |
| Outline row | **32** px; **H1/H2/H3 glyph** (20 px grid, rendered **18 px**) in the 24 px slot; weights 700/600/500, opacity 1/.86/.70 |
| Icon slot | **24** px; glyph **16** px, optically 1 px stroke; gap **8** |
| Colour tile (V2) | **24 × 24**, radius **6**; colour at **15 %** (light) / **24 %** (dark) over the panel; icon at 100 % colour |
| Chevron slot | **16** px, gap **8**; folder chevron 16 px `chevron-right`/`chevron-down` |
| Indent | level origin `L(d) = 8 + 24d`; **24 px per level** |
| Text column | folder depth d and its child page (depth d+1) share `x = 64 + 24d` |
| Guide rail | **1 px** at `x = 16 + 24k` (8 px into each ancestor level), hidden under the selected pill |
| Folder count | right aligned, 11/400, `--faint`, 8 px before text |
| Footer | **36** px; 24 px refresh button; 11 px meta right aligned |
| Motion | background-color **120 ms** ease-out only (plus existing 180/140 ms revealers) |

### 2.3 Colour tokens

| token | light | dark |
|---|---|---|
| text | `#1F2328` | `#E6EDF3` |
| muted (meta) | `#6B7280` | `#B0B6BB` |
| faint (section labels, counts, chevrons) | `#8792A2` | `#A2AAB4` |
| accent | `#1F6FEB` | `#58A6FF` |
| hover | `rgba(0,0,0,.04)` | `rgba(255,255,255,.06)` |
| selected V1 | `#EDF2FE` | `#3B4755` (`rgba(88,166,255,.16)` over `#353535`) |
| selected V2 | `color-mix(notebook colour 9 %, panel)` + 3 px strip | `color-mix(notebook colour 9 %, panel)` + 3 px strip |
| notebook/section tile | `color-mix(notebook colour 15 %, panel)` | `color-mix(notebook colour 24 %, panel)` |
| hairline | `#E6E9EE` | `rgba(255,255,255,.10)` |
| guide rail | `#E1E4E9` | `rgba(255,255,255,.09)` |
| icon idle | `#5C6470` | `#A9B2BD` |
| search field | `#FBFBFC` / border `#E3E6EB` | `#232426` / border `#33363A` |
| notebook/section colours | existing `notebook-colors.ini` + `NotebookColors::adjustForTheme()` (unchanged) | same |

### 2.4 Round 2 adjustments (after review)

Two review points were addressed:

1. **“The colour rendering area is too small.”** The 6 px dot was replaced by a 24 px soft colour tile
   (15 % in light, 24 % in dark) carrying the 16 px icon at full colour. The selected state also gained a
   9 % colour wash and a 3 px strip instead of 2 px.
2. **“The 1/2/3 under the page outline don’t look good.”** The numeric circles were replaced by Fluent
   **H1/H2/H3** glyphs (20 px grid, rendered 18 px); the row weights/opacity stay 700/600/500 and 1/.86/.70.

Options considered:

![colour and outline options](phase0/variants-round2.png)

- Colour: A 6 px dot (old) · B tinted icon only · **C soft 24 px tile (chosen)** · D tile + 9 % selected
  wash (chosen together with C) · E solid tile (rejected: too heavy, becomes a coloured block).
- Outline: **O1 no marker** (cleanest, loses the explicit level) · O2 9 px `H1` text tags · O3 tick bar
  14/11/8 px (elegant but level not self-explanatory) · **O4 Fluent H1/H2/H3 glyphs (chosen)**.

Neutral vs. washed selection, and ticks vs. H glyphs, side by side at 1:1:

![round 2 panels](phase0/v2-round2-abc.png)

`v2-round2-abc` from left to right: ticks + neutral pill · ticks + 9 % wash · H glyphs + 9 % wash.
The last one is the new canonical V2 mockup (`v2-light.png`).

### 2.5 Implemented screenshots (final build, 1:1 crops from the real window)

Light, 300 px dock:

![implemented light](phase0/p9-dock-light.png)

Dark theme (`GTK_THEME=Adwaita:dark`), 300 px:

![implemented dark](phase0/p9-dock-dark.png)

Narrow dock (200 px, D5): the current page keeps `3 页`, other page rows drop the parent line:

![implemented narrow](phase0/p9-dock-narrow.png)

Full window (light) and the built-in sidebar recalled by Ctrl+B (4 remaining tabs):

![full window](phase0/p9-window-light.png)

![built-in recall](phase0/p9-builtin-recall.png)

---

## 3. Recommendation and visual reasoning

**Recommend V2, with V1 kept as a one-class fallback.**

Why V2:

1. **The dock now has its own identity.** As a built-in tab, the notebook tree had to look like the other
   four tabs. As a standalone dock it can carry a semantic icon language (notebook vs section), which is
   exactly what OneNote uses this space for.
2. **Zero horizontal cost.** V1 and V2 use the same 24 px leading slot and the same 24 px indent, so the
   text column is identical (`64 + 24d`). V2 buys recognition without stealing label width from a 300 px
   panel.
3. **Colour hierarchy becomes intentional.** In V1 the 10 px dot is the only colour cue. In V2 the colour
   fills a 24 px tile around the 16 px glyph, and when selected it becomes a 3 px strip, a 9 % wash and a
   filled page glyph — colour communicates identity and state instead of decorating rows. This directly
   answers the round-2 feedback that the colour area was too small.
4. **The selection stays flat.** The wash is 9 %, the strip 3 px and the icon 16 px: no cards,
   no shadows, no saturated fill. The tile is a badge, not a row background.
5. **The outline reads as an outline.** The 1/2/3 circles were the one element that looked like a form
   control; H1/H2/H3 glyphs keep the level explicit while matching the paper heading levels (26/20/15 pt).

What V1 still does better: the solid 10 px dots are a stronger single colour note at a glance, and V1 is a
strictly smaller visual leap from P8. If the tiles ever feel too present in a deep tree, switching to V1
is one CSS/row-factory branch — no data changes.

Rejected on purpose: solid 24 px colour tiles (too heavy, read as coloured blocks), tinted-icon-only
(colour area still too small), numeric level circles (round-2 feedback), text `H1` tags at 9 px (the Fluent
glyphs are optically better), and outline icons on the two section labels (noise without information).

---

## 4. Icon set — exact list, source, licence

All icons from **Microsoft Fluent UI System Icons**, MIT licence
(`Copyright (c) 2020 Microsoft Corporation`).
Upstream: <https://github.com/microsoft/fluentui-system-icons>
Licence text: <https://github.com/microsoft/fluentui-system-icons/blob/main/LICENSE>

Set: **13 icons = 10 row/action icons + 3 outline level glyphs** (round-2 addition).

Normalisation applied for this fork:

- 16 px grid (`viewBox 0 0 16 16`) rendered at **16 px**, inside a **24 px** slot → uniform 1 px optical stroke.
- `Notebook Section` is not published on the 16 px grid; the 20 px grid version is used and rendered at 16 px.
- The three `Text Header` glyphs are only published on the 20/24 px grids; the 20 px version is rendered at
  **18 px** in the 24 px outline slot.
- `width`/`height` attributes removed; `fill="#000000"` (symbolic mask — GTK3 recolours from the CSS `color`).
- Files installed as `xopp-nb-*-symbolic.svg` so `GtkImage` gets symbolic recolouring in both themes and in
  the selected/accent state.

| # | Installed name | Fluent asset | Upstream URL | Grid | Used for |
|---|---|---|---|---|---|
| 1 | `xopp-nb-notebook-symbolic.svg` | `ic_fluent_notebook_16_regular` | <https://github.com/microsoft/fluentui-system-icons/blob/main/assets/Notebook/SVG/ic_fluent_notebook_16_regular.svg> | 16 | V2 notebook row, dock header |
| 2 | `xopp-nb-section-symbolic.svg` | `ic_fluent_notebook_section_20_regular` | <https://github.com/microsoft/fluentui-system-icons/blob/main/assets/Notebook%20Section/SVG/ic_fluent_notebook_section_20_regular.svg> | 20 (render 16) | V2 section row |
| 3 | `xopp-nb-page-symbolic.svg` | `ic_fluent_document_16_regular` | <https://github.com/microsoft/fluentui-system-icons/blob/main/assets/Document/SVG/ic_fluent_document_16_regular.svg> | 16 | page rows (idle) |
| 4 | `xopp-nb-page-filled-symbolic.svg` | `ic_fluent_document_16_filled` | <https://github.com/microsoft/fluentui-system-icons/blob/main/assets/Document/SVG/ic_fluent_document_16_filled.svg> | 16 | page row selected (V2) |
| 5 | `xopp-nb-chevron-down-symbolic.svg` | `ic_fluent_chevron_down_16_regular` | <https://github.com/microsoft/fluentui-system-icons/blob/main/assets/Chevron%20Down/SVG/ic_fluent_chevron_down_16_regular.svg> | 16 | expanded folder, outline expanded |
| 6 | `xopp-nb-chevron-right-symbolic.svg` | `ic_fluent_chevron_right_16_regular` | <https://github.com/microsoft/fluentui-system-icons/blob/main/assets/Chevron%20Right/SVG/ic_fluent_chevron_right_16_regular.svg> | 16 | collapsed folder, tree collapsed |
| 7 | `xopp-nb-chevron-up-symbolic.svg` | `ic_fluent_chevron_up_16_regular` | <https://github.com/microsoft/fluentui-system-icons/blob/main/assets/Chevron%20Up/SVG/ic_fluent_chevron_up_16_regular.svg> | 16 | dock header collapse (expanded) |
| 8 | `xopp-nb-search-symbolic.svg` | `ic_fluent_search_16_regular` | <https://github.com/microsoft/fluentui-system-icons/blob/main/assets/Search/SVG/ic_fluent_search_16_regular.svg> | 16 | search field leading icon |
| 9 | `xopp-nb-refresh-symbolic.svg` | `ic_fluent_arrow_clockwise_16_regular` | <https://github.com/microsoft/fluentui-system-icons/blob/main/assets/Arrow%20Clockwise/SVG/ic_fluent_arrow_clockwise_16_regular.svg> | 16 | refresh (footer) |
| 10 | `xopp-nb-close-symbolic.svg` | `ic_fluent_dismiss_16_regular` | <https://github.com/microsoft/fluentui-system-icons/blob/main/assets/Dismiss/SVG/ic_fluent_dismiss_16_regular.svg> | 16 | close dock (header) |
| 11 | `xopp-nb-h1-symbolic.svg` | `ic_fluent_text_header_1_20_regular` | <https://github.com/microsoft/fluentui-system-icons/blob/main/assets/Text%20Header%201/SVG/ic_fluent_text_header_1_20_regular.svg> | 20 (render 18) | outline H1 marker |
| 12 | `xopp-nb-h2-symbolic.svg` | `ic_fluent_text_header_2_20_regular` | <https://github.com/microsoft/fluentui-system-icons/blob/main/assets/Text%20Header%202/SVG/ic_fluent_text_header_2_20_regular.svg> | 20 (render 18) | outline H2 marker |
| 13 | `xopp-nb-h3-symbolic.svg` | `ic_fluent_text_header_3_20_regular` | <https://github.com/microsoft/fluentui-system-icons/blob/main/assets/Text%20Header%203/SVG/ic_fluent_text_header_3_20_regular.svg> | 20 (render 18) | outline H3 marker |

Fallback (only if `Notebook Section` is rejected): `folder_16_regular`
<https://github.com/microsoft/fluentui-system-icons/blob/main/assets/Folder/SVG/ic_fluent_folder_16_regular.svg>
— A/B preview: `build/phase0/evidence/v2-section-ab.png`.

Ready-to-install files (normalised, renamed): `build/phase0/icons/ready/` (13 files).
Licence copy kept at `build/phase0/icons/LICENSE-fluentui-system-icons.txt`.

Install location: `ui/iconsNotebook/hicolor/scalable/actions/` (new dir). `install(DIRECTORY ui …)`
already ships it; `MainWindow::updateColorscheme()` gets one extra
`gtk_icon_theme_prepend_search_path(uiPath / "iconsNotebook")` so the icons exist regardless of the
Color/Lucide and light/dark choice.

---

## 5. Standalone dock — mounting plan

### 5.1 Ownership and widget tree

Today:

```
MainWindow
  mainContentContainer (GtkBox)
    panelMainContents (GtkPaned)
      #sidebar (GtkBox: tab strip + #sidebarContents)
        Sidebar: [Notebook tab] [Index] [Page preview] [Layer] [Layer background]
      #boxContents (xournal view)
```

After:

```
MainWindow
  mainContentContainer
    panelMainContents (GtkPaned)
      side widget = NotebookDock (SidebarNotebook root)   ← new, replaces the tab
                    | built-in #sidebar                   ← unchanged, 4 remaining tabs
                    | (none)
      #boxContents
```

- `Sidebar` loses the notebook tab (`Sidebar.cpp:39-45`): 4 tabs remain; CSS and behaviour untouched.
- `Control` owns the dock: `std::unique_ptr<SidebarNotebook> notebookDock` created in
  `Control::initWindow()` **after** `MainWindow` and `Sidebar` (the search accel group needs an existing
  window, `SidebarNotebook.cpp:370-377`).
- `MainWindow::attachNotebookDock(SidebarNotebook*)` stores the widget, registers the close callback and
  applies the persisted visibility/width.
- `SidebarNotebook` keeps its header/search/tree/outline/footer; the only new chrome is the 24 px close
  button in the header and the `chevron-up` collapse glyph.

### 5.2 Side-panel state machine (recommended: one slot, dock precedence, sidebar recall)

Two persisted preferences: `dockVisible` (`notebook-ui.ini [dock] visible`) and `sidebarPref`
(`settings.xml showSidebar`). The effective panel:

```
effective = dockVisible ? Dock : (sidebarPref ? Builtin : None)
```

| dockVisible | sidebarPref | effective panel | Show Sidebar menu |
|---|---|---|---|
| false | false | none (paned removed, main content alone — upstream path) | unchecked |
| false | true | built-in sidebar | checked |
| true | false | dock | unchecked |
| true | true | dock (built-in recalled when the dock closes) | unchecked (the menu mirrors what is **visible**) |

Rules:

- `Ctrl+B` / the dock action changes only `dockVisible` and writes only `notebook-ui.ini`. It never calls
  the Show Sidebar handler and never writes `settings.xml`.
- Closing the dock with `sidebarPref=true` brings the built-in sidebar back — nothing is lost.
- **Show Sidebar** keeps its action/handler: enabling it sets `sidebarPref=true` and `dockVisible=false`
  (the built-in takes the slot); disabling sets `sidebarPref=false`. After any panel change the
  `SHOW_SIDEBAR` action state is refreshed to `effective == Builtin` so the check mark matches the screen.
- Startup order: load `sidebarPref`, then dock state; `dockVisible=true` wins visually and the built-in
  returns as soon as the dock is closed.
- Width: dock width and built-in sidebar width are stored separately; `updatePanedPosition()` uses the
  width of the **currently packed** side widget. Dock width is read from `notebook-ui.ini`, saved on
  hide, on separator drag (debounced 400 ms) and in `Control::saveSettings()`.
- Left/right: reuse `isSidebarOnRight()` and the existing pack/unpack order (and the GTK dead-region
  workaround) by parameterising the child widget; no new side-switch code.
- View modes: `Control::loadViewMode()` currently calls `win->setSidebarVisible(settings->isSidebarVisible())`
  directly (`Control.cpp:2288-2297`). With a shared slot, F11/F5 would otherwise evict the dock. Per D6,
  route that call through `MainWindow::applySidePanelRequest(bool)`: if the dock is the active panel, the
  view-mode flag only shows/hides it temporarily (persisted dock state untouched); otherwise the built-in
  sidebar behaves exactly as today. Re-evaluate on exit from the mode with the same helper.
- Alternative if simultaneity is required later: nest a second `GtkPaned` inside the side slot
  (dock | built-in sidebar). Not proposed now: it doubles the paned bookkeeping and is not needed for the
  stated goal.

### 5.3 Persistence — `notebook-ui.ini`

`NotebookUiState` (already the `[expanded]` owner, `notebook-ui.ini`) gains a `[dock]` group. One owner,
one writer → no key stomping between expansion saves and width saves.

```ini
# Expanded notebook folders...
[expanded]
汇编语言=1
汇编语言/第1章 汇编基础=1

[dock]
visible=true
width=300
```

- Missing file / corrupt file → `visible=true`, `width=300`, all folders collapsed (current behaviour).
- Width clamped to 200–640; integer logical px, DPI-independent.
- Expansion debounce stays 500 ms; width save debounce 400 ms; both use the existing atomic
  write + rename path (`NotebookUiState.cpp:89-124`).
- `settings.xml` remains the owner of the built-in sidebar width and visibility.

### 5.4 Ctrl+B and F12

- New stateful window action `win.notebook-dock` (boolean state = dock visible), added to the window
  action map in `MainWindow::registerDockAction()`:
  - `Ctrl+B` via `gtk_application_set_accels_for_action(app, "win.notebook-dock", {"<Ctrl>b"})`.
    GTK canonicalises the query to `<Primary>b` (the dock selftest accepts both).
  - View menu item `_Notebook Dock` directly after `Show Sidebar`, with no explicit `accel` attribute;
    `GtkModelMenuItem` resolves the app accel, so the menu shows `Ctrl+B` (verified visually and in the
    dock selftest). The check mark follows the action state.
  - The activate handler calls `MainWindow::setNotebookDockVisible(!visible)` directly; `Control` owns the
    dock (`getNotebookSidebar()`) and `Control::saveSettings()` persists the visible panel width via
    `MainWindow::saveSidePanelSize()`.
- `F12`: delete only the accel attribute from `ui/mainmenubar.xml:209-213`. The menu item, action, state and
  left/right logic stay. No app-level F12 accelerator remains; the key is left free for PenPad (PenPad
  currently registers only `<Ctrl><Alt>F13`, so nothing else claims F12).
- `Ctrl+B` while a text editor is open must stay **bold** (`TextEditorKeyBindings.h:131`): the editor
  consumes the key before the window accelerator. This is an explicit acceptance test, not an assumption.
- `Ctrl+B` must not toggle the built-in sidebar: it changes only the dock's own visibility
  (`notebook-ui.ini`). While the dock occupies the slot the built-in sidebar is out of view but its
  persisted preference is untouched; closing the dock brings it back. The Show Sidebar menu item mirrors
  the visible panel (D2).

---

## 6. Expected files and upstream diff estimate

No new C++ files. New assets only.

| File | Change | Estimate |
|---|---|---|
| `src/core/gui/MainWindow.h` | dock widget/state API | +14 |
| `src/core/gui/MainWindow.cpp` | side-slot arbiter, dock action/accel, width save/restore, icon search path | +140 / −60 |
| `src/core/control/Control.h` | dock member + getter | +5 |
| `src/core/control/Control.cpp` | create dock after window, save side sizes, show/hide dock | +14 / −1 |
| `src/core/gui/sidebar/Sidebar.cpp` | remove notebook tab (+ include) | +0 / −3 |
| `src/core/gui/sidebar/notebook/NotebookRow.h` | spec: depth, guides, second line, icon slot, strip | +12 / −3 |
| `src/core/gui/sidebar/notebook/NotebookRow.cpp` | 24 px slots, guide widgets, two-line page row, strip, colour tile | +105 / −35 |
| `src/core/gui/sidebar/notebook/SidebarNotebook.h` | dock state/close API, new members | +18 / −4 |
| `src/core/gui/sidebar/notebook/SidebarNotebook.cpp` | new CSS tokens, icon names, indent/guides, two-line meta, header close, dock state, selftests | +260 / −120 |
| `src/core/gui/sidebar/notebook/NotebookUiState.h` | `[dock]` accessors | +10 |
| `src/core/gui/sidebar/notebook/NotebookUiState.cpp` | read/write `[dock]`, single writer | +55 / −10 |
| `ui/mainmenubar.xml` | remove F12, add Notebook Dock item + Ctrl+B | +6 / −1 |
| `po/zh_CN.po` | 3 new strings (`Notebook Dock`, meta format, close tooltip) | +9 |
| `ui/iconsNotebook/hicolor/scalable/actions/*.svg` | 13 new Fluent SVGs | 13 new files |

Total source ≈ **+620 / −240 (net ≈ +380), ±25 %**; **0 new C++/H files**; 13 new asset files; 1 doc.
No CMake change (`install(DIRECTORY ui …)` already covers new icons). No `.xopp` change, no settings
schema change, no `toolbar.ini`, plugin or autosave code touched.

**Actual (`git diff --stat`): 16 files changed, +1059 / −502.** The delta over the estimate is the GTK3
row-factory rewrite (24 px slots, guide widgets, two-line rows, colour-tile/selection providers), the
MainWindow side-slot arbiter and the rewritten selftests. Still **0 new C++/H files**, 13 new SVGs, no
CMake change.

---

## 7. CSS / layout risks and mitigations

Checked against the actual runtime: **GTK 3.24.52** (MSYS2 UCRT64), CSS property list from
<https://docs.gtk.org/gtk3/css-properties.html>.

| # | Risk | Mitigation |
|---|---|---|
| 1 | GTK3 CSS **has no `height`, `gap`, `line-height`, `::before`, flex** | row heights via `min-height` + explicit `gtk_widget_set_size_request`; slots/guides/strip are real widgets; no pseudo-elements. GTK3 does support `font-family` lists, `letter-spacing`, `border-radius`, multiple backgrounds and transitions (verified). |
| 2 | Exact 36/40 px rows across DPI | measure in selftest (`row-pitch-uniform` extended: folder 36, page 40) at 100 % and 150 %; use `size_request` not only CSS. |
| 3 | `GtkSearchEntry` internal icon/padding fights the 32 px field | keep `GtkSearchEntry`; set a custom primary icon (`gtk_entry_set_icon_from_icon_name`). If the field cannot be 32 px with the icon, fall back to a GtkBox wrapper (visual result unchanged). |
| 4 | Symbolic recolouring of custom SVG icons | icons named `*-symbolic`, black mask; verify light/dark + accent in selftest. Fallback: ship 4 tinted variants (light/dark × idle/selected) and swap names on selection. |
| 5 | Tab index shift after removing the notebook tab | audit `setSelectedTab`/`getSelectedTab`/`updateVisibleTabs`; the only explicit index is the `othertab` selftest (Page Preview 2 → 1); keep `Display`-tab tests updated. |
| 6 | Two-line rows break selection/hover painting or revealers | keep the existing sibling structure (`row > vbox > [header, children]`); only the header's inner boxes change; selftest `selection-single-row`, `no-folder-icon` (V1), `page-label-no-suffix`. |
| 7 | Paned swap leaves a dead touch region (known GTK bug) | reuse the upstream remove/pack pattern; when no side panel is visible keep the paned removed exactly as today. |
| 8 | `notify::position` feedback when restoring a saved width | guard flag around programmatic `gtk_paned_set_position`; save only on user drag / hide / quit. |
| 9 | Startup layout jump when both panels were visible | apply state before the window is shown, same place as `setSidebarVisible()` in the `MainWindow` ctor; dock has precedence. |
| 10 | Shutdown crash (P8/A1 history) | no GTK calls on window-owned objects in the dock destructor; persist state from `Control::saveSettings()` before window destruction; re-run the existing exit-code-0 test. |
| 11 | 300 px / 150 % DPI: clipped labels | label ellipsis + tooltip (already); exact text column formula; test 200/300/400 px. |
| 12 | Narrow width and the new second line | below 240 px show only `· <n> 页`, never ellipsize the count; no height change (D5). |
| 13 | Scope leaks to the other four tabs | provider stays on the dock root style context only; no `add_provider_for_screen`; screenshot diff for the four tabs. |
| 14 | i18n of the new meta | new msgid `{1} · {2} pages` + zh_CN; root pages have no parent |
| 15 | Rebuild cost with icon lookups + guide widgets | icons are theme-cached; measure rebuild with the existing 300-row fixture (< 1 s, P5 baseline). |
| 16 | F12/Ctrl+B conflicts | F12 grep audit after change; Ctrl+B with open TextEditor test; `gtk_application_get_accels_for_action` selftest. |
| 17 | View modes evict the dock (`loadViewMode` calls `setSidebarVisible` directly today) | D6 routing through `applySidePanelRequest`; test F11 and F5 both directions; no sidebar flicker on mode exit. |
| 18 | Selection strip/dot ring painted over children or wrong background | strip is a child of the pill header (2 px, inset 4); dot ring colour switches per row state; selftest counts exactly one strip. |

---

## 8. Acceptance plan

### 8.1 Build / run (local install only; no tag, release or installer)

```bash
bash fork/scripts/build.sh
bash fork/scripts/install.sh
bash fork/scripts/run.sh "D:/Temp/phase0-demo/总目录.xopp"
```

Run logs are captured per test under `build/evidence/` (new round prefix `P9-`).

### 8.2 Ctrl+B / F12

| # | Test | Pass criterion |
|---|---|---|
| 1 | Press **F12** with any focus | nothing happens; no `show-sidebar` action; `settings.xml showSidebar` unchanged; View menu shows no F12 next to Show Sidebar |
| 2 | Press **Ctrl+B** with the built-in sidebar visible | dock appears; built-in sidebar out of view; `settings.xml showSidebar` still `true`; Show Sidebar menu unchecked; `[dock] visible=true` |
| 3 | Press **Ctrl+B** again | dock hidden; built-in sidebar returns (recall); Show Sidebar checked; `[dock] visible=false` |
| 4 | Show Sidebar → enable while the dock is visible | built-in sidebar takes the slot, dock hidden; `settings.xml showSidebar=true`; `[dock] visible=false` |
| 4b | Show Sidebar → disable, then Ctrl+B | no side panel, then the dock appears again |
| 5 | Ctrl+B with **menubar hidden (F10)** | still toggles |
| 6 | Open a text editor, select text, press **Ctrl+B** | text becomes bold; dock visibility unchanged |
| 7 | `gtk_application_get_accels_for_action(app,"win.show-sidebar")` | empty strv (no F12) |
| 8 | `grep -R "F12" src ui` | no matches (the only remaining references are in `fork/docs`) |
| 9 | PenPad menu entry + its own shortcut | unchanged; F12 remains unclaimed by the app for PenPad |

### 8.3 Persistence / layout

| # | Test | Pass criterion |
|---|---|---|
| 10 | Drag separator to 360, quit | `[dock] width=36x` (±1); restart → same width |
| 11 | Hide dock, quit, restart | dock hidden; no side panel |
| 12 | Delete/corrupt `notebook-ui.ini` | defaults: visible, 300, tree collapsed; no crash |
| 13 | Toggle right-to-left in View → Layout | dock moves right, width preserved, restart keeps side |
| 14 | 200 px and 640 px clamp | dock stops at min/max; labels ellipsize; meta rule D5 |
| 15 | 150 % DPI | folder rows 36, page rows 40, 16 px icons crisp, text column aligned |
| 15b | F11 fullscreen and F5 presentation (D6) | dock stays the side panel; view-mode `showSidebar` only shows/hides it; exiting restores the persisted dock state; no sidebar/dock flicker |
| 15c | View → Show Sidebar while dock is visible | built-in sidebar takes the slot (dock hidden) and the choice persists; Ctrl+B brings the dock back |

### 8.4 Appearance / regression

| # | Test | Pass criterion |
|---|---|---|
| 16 | V2 folder colour | every folder row has a 24 px soft tile in its notebook/section colour (15 % light / 24 % dark); icon at full colour; no 6 px dot |
| 16b | V2 selected row | exactly one 3 px strip, one 9 % colour wash, one filled page icon; no other row tinted |
| 16c | Outline marker | H1/H2/H3 Fluent glyphs in the 24 px slot; no numeric circles; weights 700/600/500 intact |
| 17 | V1 selected row | P8 pill `#EDF2FE`, page icon + meta accent (light/dark) |
| 18 | Hover row | 120 ms background only; guides dim; no pill bleed into children |
| 19 | Guide rails | 1 px lines at `16 + 24k`, visible for nested rows, hidden under selection |
| 20 | Page labels | no `.xopp` suffix; tooltip keeps the real relative file name |
| 21 | Other four sidebar tabs | pixel-identical to P8 (screenshot diff); no CSS leak |
| 22 | Search (Ctrl+Alt+F), result count, debounce | unchanged |
| 23 | Expansion persistence + heading collapse | unchanged |
| 24 | Heading actions Ctrl+Alt+1/2/3 | unchanged; hint popover still appears with no target |
| 25 | A1/A3 autosave | existing A3 selftest matrix still PASS; in-place save + one `.bak` unchanged |
| 26 | Plugins (LayerWorkspace, PenPad, TabletTools) | load and run as before |
| 27 | Close window | process exits **0**, no crash log, dock state written once |

### 8.5 Automated selftest additions (env-driven, like P3–P8)

- `XOPP_NOTEBOOK_SELFTEST=dock` — action/accel state, F12 absent, visibility toggle, ini round-trip,
  paned child identity, width clamp.
- `XOPP_NOTEBOOK_SELFTEST=metrics` — folder pitch 36, page pitch 40, title column `64+24d`, slot widths,
  guide count per depth, 200 px meta rule.
- `XOPP_NOTEBOOK_SELFTEST=appearance` — all 13 icons present in the active theme; one 3 px selected strip
  and one wash; V2 colour tiles = folder rows; V1 folder-icon count = 0; outline H glyphs = outline rows,
  numeric badges = 0.
- Existing tests stay green; only the `othertab` index changes (2 → 1).

Expected new log lines: `XOPP-DOCK: visible=%d width=%d`, `XOPP-UI: dock visible=… width=…`,
`XOPP-SELFTEST: PASS dock-…`.

### 8.6 Results (this build)

| Check | Result |
|---|---|
| `XOPP_NOTEBOOK_SELFTEST=all` | **26 / 26 PASS** (fresh `D:\Temp\xopp-p3-test`) |
| `XOPP_NOTEBOOK_SELFTEST=dock` | **5 / 5 PASS** (action, `<Primary>b`, F12 unbound, toggle, width) |
| F12 with the dock open | no action, no log, `settings.xml showSidebar` unchanged |
| Ctrl+B on/off | dock hides, built-in sidebar is recalled; `settings.xml showSidebar=true` untouched; `[dock] visible` flips |
| Ctrl+B while editing text | text editor consumes it (bold), dock visibility unchanged |
| F11 fullscreen | dock stays the side panel |
| F5 presentation | dock temporarily suppressed, returns on exit; persisted state untouched |
| Dock hidden at startup | built-in sidebar is shown (phase0/p9-builtin-recall.png) |
| Width | 300 persisted; 200 accepted and restored; narrow D5 shows only the current page's `3 页` |
| Dark theme | tiles/wash/strip/H glyphs render (phase0/p9-dock-dark.png) |
| Graceful shutdown | `EXITCODE=0` |
| Other four sidebar tabs | unchanged; Ctrl+B off shows the 4-tab built-in sidebar |

Implementation deviations from the plan (all intentional):

1. Page meta counts are only available for the **current document** (the tree does not open every
   `.xopp`); other page rows show just the parent name, and at < 240 px the parent is dropped too.
2. `folder`/`folders`/`page`/`pages` became translatable msgids, so the footer now reads
   `6 文件夹 · 5 页` in zh_CN (matches the mockups).
3. Dock width: default 300, accepted range 200–640. `GtkSearchEntry` is set to `width-chars=1` so it
   cannot force the dock wider than the user's width.
4. The theme and colour CSS providers are attached to every row subtree (`attachProviders`) because
   GTK3 style providers are per-style-context and do not inherit down the widget tree; the colour
   provider is generated per rebuild (tile, wash/strip, accent glyph).
5. V2 selection wash is 9 % in both themes (tile tint 15 % light / 24 % dark).
6. No new C++ class: `Control` owns `SidebarNotebook` directly and `MainWindow` packs it in the existing
   `GtkPaned`; `Sidebar` simply lost its first tab.
7. V1 was not shipped; the V1 mockups stay as the documented fallback branch.
8. The `othertab` selftest index changed from 2 to 1 (Page Preview) because the notebook tab is gone.
9. The menu item has no explicit `accel` attribute; GTK displays the app-level `<Primary>b` from the
   accel map (verified in the View menu).

---

## 9. Out of scope / explicitly not done

- No new pages, modes, tabs, pinned/recent lists or information sections.
- No changes to `.xopp`, autosave (A1/A3), `settings.xml` schema, `toolbar.ini`, plugins or shared settings.
- No public-release/security/crash-hardening work, no tags, no GitHub releases, no installers.
- No simultaneous built-in-sidebar + dock (single-slot model, D2).
- No OneNote page model, canvas or top tab bar.

---

## 10. Appendix — mockup source and reproducibility

- Mockup generator: `build/phase0/mockups/gen_mockups.py` (tokens + rows), `gen_states.py`,
  `gen_icon_set.py`; rendered by headless Chromium (`render.js`), composited by `compose.py`.
- Fonts used in the mockup: `Segoe UI Variable Text` (installed), `Microsoft YaHei UI` fallback.
- Real-window screenshot: `build/phase0/evidence/current-app-demo.png` (1280×1047; demo notebook
  `D:\Temp\phase0-demo`, app built at `0d8e21a`).
- Icon staging: `build/phase0/icons/raw16/`, `raw/`, `ready/`, `LICENSE-fluentui-system-icons.txt`.

