# P10 — Notebook library + creation actions

Status: **implemented on `master`** (P10 commit, after `07fbfa6`). Supersedes the “root = directory of
the current document” model of P9. The standalone dock, Ctrl+B/F12 split, A1/A3 behaviour and the V2
appearance tokens stay.

## 0. Implemented result

![two recorded notebooks](phase0/p10-library.png)

The left sidebar is now a **notebook library**: each recorded notebook is a row, its sections are
children, and `.xopp` files are pages. The current page (1.1 寄存器) is marked only by a 2 px
notebook-colour strip; rows are 36 px (no pill, no wash, no filled icon).

Empty state (no notebook recorded): the `+` stays available, the footer stays at the bottom:

![empty library](phase0/p10-empty.png)

Verified on the local build:

| Check | Result |
|---|---|
| `XOPP_NOTEBOOK_SELFTEST=all` | 26 / 26 PASS (notebook tree, search, outline, autosave, selection) |
| `XOPP_NOTEBOOK_SELFTEST=registry` | 19 / 19 PASS (notebooks, sections, reload, remove/missing) |
| `XOPP_NOTEBOOK_SELFTEST=create` | 9 / 9 PASS (section, blank page XML, duplicate, copy collision, validation) |
| `XOPP_NOTEBOOK_SELFTEST=click` | 1 / 1 PASS (synthetic click on a folder header toggles it) |
| `XOPP_NOTEBOOK_SELFTEST=dock` | 5 / 5 PASS (Ctrl+B/F12/width, unchanged) |
| Migration | first launch with a document and no `notebooks.ini` records each immediate subdirectory of the document directory; legacy `[expanded]` keys are converted to absolute paths (verified) |
| Generated blank `.xopp` | opens in Xournal++ (`Test Page.xopp` title, one page) |
| Dialogs | open-notebook folder chooser, section name, new-page blank/copy modes and remove confirmation implemented and exercised; blank page created through the dialog |
| Selected row | 36 px, 2 px colour strip only; no pill/wash/filled icon |
| Empty state | `+` remains, hint + `ON THIS PAGE`, footer at the bottom |


## 1. Approved model

- A **notebook** is a directory the user opens once; it is recorded in `notebooks.ini` and stays in
  the sidebar until removed from the list. Files are never deleted by the app.
- A **section** is a subdirectory of a notebook.
- A **page** is a `.xopp` file in a notebook root or section.
- The dock shows **all recorded notebooks** at once (`NOTEBOOKS`), each expandable to sections/pages.
  There is no single “root” derived from the open document any more.
- `+` in the dock header = **Open notebook** (folder chooser). No “new notebook directory” action;
  the user can create a folder in the chooser if needed.
- Click a notebook/section = expand/collapse. Double-click = open its first `.xopp` (recursive);
  if empty, offer “new page”.
- Right-click entries:
  - notebook: New section…, New page…, Open first page, Remove from list, Change color…, Reset color.
  - section: New page…, Open first page, Change color…, Reset color.
  - page: Open, New page (this folder), Show in file manager.
- New page dialog has two modes: **blank `.xopp`** (name + one page) and **copy an existing
  `.xopp`** into the target folder (collision → `name (2).xopp`). Copy, never move.
- No rename/delete/move of files or directories in this round. “Remove from list” only forgets the
  directory.

## 2. Appearance changes (post-P9 review)

- page rows: 40 → **36 px**, two lines kept but compact (title 13/600, meta 11 muted);
- folder rows: 36 px unchanged;
- the selected/current page row has **no extra height**, no pill/wash, no filled icon; only a
  **2 px** notebook-color left strip (the 3 px strip/wash/gradient classes are removed from the
  selected state);
- header title becomes **Notebooks** (translated), no root color dot; add button on the left of the
  collapse button;
- footer counts notebooks and files: `N notebooks · M files` (translated singular/plural);
- empty state when no notebooks: “No notebooks yet. Click + to open one.”

## 3. Storage

`<config>/notebooks.ini` (new):

```ini
# Notebook directories shown in the sidebar. Removing a line only forgets the directory.
[notebooks]
D%3A%5CNotes%5C%E6%B1%87%E7%BC%96%E8%AF%AD%E8%A8%80=1
...
[meta]
migrated=1
```

- keys = `NotebookColors::escapeKey()` of the normalized absolute UTF-8 path; value `1`.
- display order = file name, `g_utf8_collate`.
- missing directories stay in the file, are skipped by the tree and logged.
- migration is one-shot: if the registry has never been written and a document is open, add each
  immediate subdirectory of the document's directory as a notebook; then mark `migrated=1`.
  Old `[expanded]` keys are relative to that directory and are converted to absolute paths once.

`notebook-ui.ini` keeps `[dock] visible/width` and `[expanded]` (now absolute folder paths).

`notebook-colors.ini` keys become `<normalized notebook path>` for notebooks and
`<normalized notebook path>/<relative section path>` for sections. Old relative overrides are not
migrated (the user has no manual overrides); automatic colors are stable per path.

## 4. Component interfaces

### NotebookRegistry (`src/core/gui/sidebar/notebook/NotebookRegistry.{h,cpp}`)

```cpp
class NotebookRegistry {
public:
    enum class AddResult { Added, AlreadyPresent, Invalid };
    struct Entry { fs::path path; bool missing = false; };

    explicit NotebookRegistry(fs::path configFile);
    auto load() -> bool;
    auto save() const -> bool;
    void refreshMissing();
    auto entries() const -> const std::vector<Entry>&;
    auto add(const fs::path& path) -> AddResult;   // does not save
    auto remove(const fs::path& path) -> bool;     // does not save
    auto contains(const fs::path& path) const -> bool;
    void clear();
    auto configFilePath() const -> const fs::path&;
    auto isMigrationDone() const -> bool;
    void setMigrationDone(bool done);
    static auto normalizeKey(const fs::path& path) -> std::string;
};
```

- no GTK dependency; glib + filesystem only.
- `normalizeKey`: absolute + `lexically_normal` + generic UTF-8; lowercase ASCII on Windows.
- atomic save (temp + rename), same pattern as `NotebookUiState`.

### NotebookFs (`src/core/gui/sidebar/notebook/NotebookFs.{h,cpp}`)

Pure filesystem helpers used by the dialog and the dock.

```cpp
namespace NotebookFs {
enum class Error { None, InvalidName, AlreadyExists, NoSuchDirectory, NotADirectory,
                   PermissionDenied, IoError };
struct Result { Error error; fs::path path; std::string message; explicit operator bool() const; };
struct PageTemplate { double width = 612.0; double height = 792.0; std::string background = "#ffffffff"; };

auto trimmed(const std::string&) -> std::string;
auto validateName(const std::string&) -> std::optional<std::string>; // localized reason
auto pageFileName(const std::string&) -> std::string;               // adds .xopp
auto createSection(const fs::path& notebook, const std::string& name) -> Result;
auto createBlankPage(const fs::path& folder, const std::string& name, const PageTemplate&) -> Result;
auto copyExistingPage(const fs::path& source, const fs::path& folder) -> Result;
auto findFirstPage(const fs::path& folder) -> fs::path;             // recursive, sorted
}
```

- names: trim; reject empty, `.`/`..`, `< > : " / \ | ? *`, control chars, trailing dot/space,
  Windows reserved device names, > 120 UTF-8 bytes.
- blank page: plain-XML `.xopp`, one page, `<background type="solid" color="..."/>`, empty layer.
- copy: unique target, never overwrite; `fs::copy_file`.
- all conversions UTF-8→path via `fs::path(xoj::util::utf8(s))`, path→UTF-8 via
  `std::string(char_cast(p.u8string()))`.

### NotebookDialogs (`src/core/gui/sidebar/notebook/NotebookDialogs.{h,cpp}`)

```cpp
namespace NotebookDialogs {
struct NewPageRequest { enum class Mode { Blank, Copy }; Mode mode = Mode::Blank;
                        std::string name; fs::path source; };

auto chooseNotebookDirectory(GtkWindow* parent, fs::path* out) -> bool;
auto askSectionName(GtkWindow* parent, const std::string& notebookName, std::string* out) -> bool;
auto askNewPage(GtkWindow* parent, const fs::path& folder, NewPageRequest* out) -> bool;
auto confirmRemoveNotebook(GtkWindow* parent, const fs::path& path) -> bool;
void showError(GtkWindow* parent, const std::string& title, const std::string& message);
}
```

- uses `GtkFileChooserNative`; `.xopp` filter for the source picker;
- OK stays insensitive while the current mode is invalid; inline error label;
- all user strings with `_()`.

## 5. Dock integration (T4, lead)

- `SidebarNotebook` owns a `NotebookRegistry`; `buildTree()` iterates `entries()`:
  notebook rows at depth 0, sections at depth 1, pages at depth 2 (a page directly in the notebook
  root is rendered at depth 2, aligned with section pages, parent meta = notebook name).
- Colors: notebook keys resolved as one sibling group; section keys resolved per notebook; pages
  inherit. The old root color/header dot is removed.
- `+` button → `chooseNotebookDirectory` → `registry.add` + save → rebuild → expand/scroll.
- Context menus: new section/page, open first page, remove notebook, colors; page menu.
- New section/page flows use `NotebookFs`; on success expand ancestors, rebuild, open new page.
- Expansion state: absolute folder path strings; migration as in §3; `NotebookUiState` unchanged
  API, only the sidebar writes absolute keys.
- `findFirstPage` on double-click; empty → new page dialog.
- Footer: notebook count + file count; empty state; search/outline unchanged, ancestor marking stops
  at the notebook root.
- Selftests: new `create` mode (temporary notebook dir under the test root), registry test, and a
  rewritten `all` mode that uses a dedicated test registry (env
  `XOPP_NOTEBOOK_SELFTEST_REGISTRY`) so the user's notebook list is never touched.

## 6. Task split (actual)

| Task | Owner | Files / result |
|---|---|---|
| T1 registry | agent-1 | `NotebookRegistry.{h,cpp}` (header by lead), 334 lines, self-tested |
| T2 filesystem | agent-2 | `NotebookFs.{h,cpp}` (header by lead), 519 lines, 120-check scratch harness |
| T3 dialogs | agent-3 | `NotebookDialogs.{h,cpp}` (header by lead), 491 lines; Add icon by lead |
| T4 dock integration | lead | `SidebarNotebook.{h,cpp}`, `NotebookRow.cpp`, header/menus/po/CMake |
| T5 verification | lead | selftest modes `registry`/`create`, all/dock regression, evidence/docs |

New files are picked up by the existing CMake GLOB after `fork/scripts/configure.sh`.

## 7. Implementation notes, deviations and limitations

1. **No “new notebook” folder action.** The `+` button opens a directory chooser; the user can create
   a folder in that dialog. This is the approved “打开笔记本” replacement.
2. **Blank-area creation.** There is no literal right-click handler on the empty list background. In a
   notebook without sections, right-click the notebook row and choose “New page…”; right-clicking any
   page row also offers “New page in this folder…”. This covers the requested flow with one entry
   point that is never ambiguous when several notebooks are listed.
3. **Missing notebooks.** A recorded directory that has disappeared stays in `notebooks.ini` (so it
   returns when the drive is reconnected) but is skipped in the tree; there is no warning row yet.
4. **Copy, never move.** “Copy an existing .xopp” copies the file into the target folder with a
   ` (2)`, ` (3)`, … suffix on collision and opens the copy; the source is untouched.
5. **No rename/delete/move.** “Remove from list…” only forgets the directory; files are never deleted.
6. **Selected row.** Page and folder rows are 36 px. The current page is marked by a 2 px
   notebook-colour strip only; the P9 pill/wash/gradient and the filled page icon are gone.
7. **Colours/expansion keys** are absolute-path based. Old relative `[expanded]` keys are converted by
   the one-shot migration; old relative colour overrides are not migrated (this profile has none).
8. Page meta keeps the current document's page count only; other page rows show the parent name.
9. Selftests that exercise the tree need a dedicated registry:
   `XOPP_NOTEBOOK_SELFTEST_REGISTRY=D:\Temp\xopp-p3-test\test-notebooks.ini` (the `all` mode can add
   the test notebook to it, but never to the user's list).
10. The registry file is `<config>/notebooks.ini`; dock visibility/width and absolute expansion keys
    stay in `<config>/notebook-ui.ini`. `notebook-colors.ini` keys are
    `<normalized notebook path>` / `<normalized notebook path>/<relative section>`.

## 8. Local install (2026-12-06)

`fork/scripts/install.sh` now:

1. builds the app (default target) and the `translations` target;
2. packages the full Windows runtime into `build/dist` **without** producing an NSIS installer
   (`XOPP_SKIP_INSTALLER=1`);
3. deploys it to **`C:\Program Files\Xournal++ Notebook`** through
   `fork/scripts/deploy-elevated.ps1` (UAC prompt, robocopy `/E`, keeps `Uninstall.exe`);
4. removes the legacy local `install/` folder under Projects.

`XOPP_INSTALL_PREFIX` overrides the target. `fork/scripts/run.sh` runs
`C:\Program Files\Xournal++ Notebook\bin\xournalpp.exe` (fallback: legacy `install/`, then build).
No tag, release or installer is produced.

## 9. P11 (2026-12-06) — manual sections, larger UI, better menus

### Sections are curated, not scanned

- P10 scanned every subdirectory of a notebook as a section. P11 records sections explicitly in
  `notebooks.ini`:
  ```ini
  [sections]
  <escaped absolute section path>=<normalized notebook key>
  ```
  The value is `NotebookRegistry::normalizeKey(notebook)` (forward slashes), not a native backslash
  path, so GKeyFile values stay simple.
- Only recorded sections are shown; other subdirectories are invisible. Missing sections are kept
  in the file but skipped in the tree.
- Notebook context menu: **Expand/Collapse notebook**, **New section folder…** (creates a directory
  inside the notebook and records it), **Add existing section…** (folder chooser, must be inside the
  notebook), New page…, Open first page, colours, **Remove from list…**.
- Section context menu: Expand/Collapse section, New page…, Open first page, colours,
  **Remove section…** (record only; files are never deleted).
- The old one-shot migration that auto-added the document directory's subdirectories as notebooks is
  removed. An empty library stays empty until `+` is used.

### Larger type / icons

| Element | P10 | P11 |
|---|---|---|
| header / title | 40 px / 13 px | 44 px / 15 px |
| search | 32 px | 36 px / 14 px |
| folder row | 36 px | 40 px |
| page row | 36 px | 44 px |
| heading row | 32 px | 36 px |
| icon slot | 24 px | 28 px |
| folder/page icon | 16 px | 18 px |
| H1/H2/H3 glyph | 18 px | 20 px |
| title / meta | 13 / 11 | 14 / 12 |
| footer | 36 px | 40 px |
| selected strip | 2 × 24 px | 2 × 30 px |

### Context menus

Plain labels were replaced with icon + label items (18 px icons), grouped with separators:

- notebook: Expand/Collapse, New section folder…, Add existing section…, New page…, Open first page,
  Change color…, Reset to automatic, Remove from list…;
- section: Expand/Collapse, New page…, Open first page, colours, Remove section…;
- page: Open, New page in this folder….

Dynamic labels reflect the current expanded state; “Open first page” is insensitive when the folder
has no `.xopp`. A new Fluent `xopp-nb-color-symbolic` icon is used for colour actions (15 icons total).

### Verification

- `all` 26/26, `registry` 19/19 (notebooks + sections), `create` 9/9, `dock` 5/5, `click` 1/1.
- Manual tree test: `NoteA` with on-disk `SecA` and `SecB` shows **only SecA** after recording it;
  SecB is not auto-detected.
- Real mouse clicks: notebook expand/collapse, section expand, page open, outline.

## 10. P12 (2026-12-06) — larger again, popover menus, no double-click refresh

P11's sizes and GtkMenu were still too small / unclickable in use. P12 supersedes them:

| Element | P11 | P12 |
|---|---|---|
| header / title | 44 px / 15 px | 52 px / 17 px |
| search | 36 px / 14 px | 44 px / 16 px |
| folder / page / heading | 40 / 44 / 36 | 48 / 52 / 40 |
| icon slot | 28 px | 34 px |
| folder/page icon | 18 px | 22 px |
| H1/H2/H3 glyph | 20 px | 24 px |
| title / meta | 14 / 12 | 16 / 13 |
| footer | 40 px | 48 px |
| selected strip | 2 × 30 | 2 × 36 |
| dock width | default 300 | default 340, min 260 |

- Context menus are now **GtkPopover + real GtkButton rows**, not GtkMenu. Each row has a 20 px
  icon, 15 px label, hover/active background, separators, dynamic Expand/Collapse and disabled
  “Open first page”. The popover opens to the right, is modal, and the right-clicked row keeps a
  context highlight until it closes. Clicking “New section folder…” was verified to open the
  “New section” dialog, so menu items are genuinely clickable.
- The double-click branch that opened the first page is removed. Double-clicking a notebook only
  produces the normal single-click expand/collapse; it no longer opens a file or rebuilds the tree.
- Selftests: 26 + 19 + 9 + 5 + 1 = 60, all passing; row pitch 52, folderH 48/pageH 52, icons 22,
  H glyph 24.

## 11. P13 (2026-12-06) — selected page colour emphasis

P12 / P10.1 had reduced the selected page to a 2 px strip. P13 restores a clearly coloured
selection without changing row metrics:

- 4 px full-intensity colour rail on the left (40 px tall, inset 6 px);
- 13 % (light) / 24 % (dark) tint of the page colour across the rounded row;
- the page glyph itself is tinted with the section colour;
- title, row height (52 px), padding and ellipsis are unchanged, so selecting another page never
  shifts the tree.

The CSS is generated per registered colour key in `rebuildColorCss()`, so it follows notebook /
section colour overrides automatically. Verified visually on `openme` (green tint/rail/glyph) and
by the full 60-check selftest suite.

## 12. P14 (2026-12-06) — page context menu: no Open, Delete file

- Page rows are still opened by a single click; the context menu no longer duplicates “Open”.
- Page context menu: **New page in this folder…** + separator + **Delete file…**.
- Delete asks for confirmation (full path, “The file will be moved to the recycle bin.”) and uses
  g_file_trash; the tree is rebuilt and the file remains recoverable from the recycle bin.
- If the file is the currently open document, deletion is refused with a message asking to open
  another page first, so autosave cannot recreate/overwrite a file that was moved away.
- New Fluent trash icon; icon count is now 16/16. Verified end-to-end on a temp delete-me.xopp
  (row disappeared, log: moved page to recycle bin) and all 60 selftests pass.

## 13. P15 (2026-12-06) — new page from a PDF

- The New page dialog has a third mode, **From a PDF**: choose the PDF, the destination name is
  prefilled from the PDF stem and remains editable, then a .xopp is created and opened.
- NotebookFs::createPageFromPdf(pdf, folder, name) uses Xournal++'s own PDF loader
  (Document::readPdf(..., initPages=true, attach=false)) and SaveHandler, i.e. the same
  serialization path as the CLI saveDoc():
  - one page per PDF page, with the PDF page size;
  - <background type="pdf" domain="absolute" filename="..." pageno="N"/> (filename is normalized
    relative to the new .xopp by SaveHandler); only the first page repeats the filename;
  - the PDF is **referenced**, not copied. The dialog says this explicitly; moving/deleting the PDF
    later breaks the background, just like a PDF opened in Xournal++ and saved as .xopp;
  - collisions get  (2),  (3), …; a failed save removes the partial output.
- Verified: a 1-page 508×725 PDF → 1 page; a 13-page 960×540 PDF → 13 pages, file opened by the
  app, tree row shows "13 页"; zh_CN strings installed; 60 selftests still pass.

## 14. P16 (2026-12-06) — rename pages, sections and notebooks

- Context menus now include **Rename file…** (page), **Rename section…** and **Rename notebook…**.
  The dialog pre-fills the current name, validates it with NotebookFs::validateName, and warns that
  the name on disk changes.
- Backend:
  - NotebookFs::renamePage(page, newBaseName) renames inside the same folder, preserves/accepts
    a .xopp suffix, refuses to overwrite;
  - NotebookFs::renameDirectory(dir, newName) renames sections and notebook roots, refuses to
    overwrite.
- Registry/UI follow-up:
  - sections: NotebookRegistry::renameSection() updates the absolute path (and nested section paths);
    the section colour override moves old key → new key, expanded state moves old path → new path;
  - notebooks: NotebookRegistry::renameNotebook() updates the notebook, nested notebooks and every
    section path/owner; notebook colour, section colours, notebook and section expansion keys are
    migrated to the new paths.
- Safety: a page that is currently open, or a section/notebook containing it, is refused with
  “open another page before renaming”, because the open document's file path cannot be moved
  underneath it safely.
- Verified end-to-end on a temp tree: page2.xopp → renamed.xopp, SectionRename → SectionNew,
  NoteRename → NoteNew;
otebooks.ini ended with
  [notebooks] ...\NoteNew and [sections] ...\NoteNew\SectionNew=.../notenew.
  All 60 selftests pass.
- Caveat: renaming a section/notebook moves directories. PDF-background .xopp files whose PDF is
  referenced via a relative path outside the moved tree may need the PDF re-linked; renaming a page
  inside the same directory does not affect relative PDF paths.

## 15. P17 (2026-12-06) — trailing count removed, right-side chevron, press feedback

- The trailing number on notebook/section rows was removed. It only counted .xopp files directly
  at the folder root and read as a total, so it was misleading. Page rows keep their
  “section · N pages” meta line.
- Folder disclosure arrows moved from the leading edge to the **trailing edge**; the row's left
  padding is now symmetric (8 px), giving the label more room.
- Click feedback:
  - left press adds lw-pressed (light 9 % / dark 13 % stronger background, chevron turns accent);
  - button release or a 180 ms fallback timer removes it;
  - hover turns the chevron from faint to muted; revealer animation unchanged.
- Verified on the real three-notebook sidebar (大学物理 / 电路基础 / 数电): no trailing numbers,
  right-side chevrons, expanded section and pages render normally; all 60 selftests pass.
