# Editable text cards

Use a personal note to record your interpretation next to the evidence. You can start a note on an empty canvas, paste an explanation from another application, or drag in plain text. Everything stays in the local project. No PDF, browser integration or online service is required.

![A note open for editing beside a synthetic paper and an extracted chart](../Images/Editable_Text_Card_Editing.png)

## Work with a paper

1. Press **Ctrl+N** for a clean project and **Ctrl+O** to open a paper. With **C**, draw a rectangle around a figure and drag the crop onto the canvas. With **S**, select a paragraph in the reader and drag it to keep its source.
2. Press **T** or click **Text**. Click an empty spot and type immediately. The blue outline marks the active editor. Press **Enter** for a new line. Use **Ctrl+Enter** or click outside to commit. The tool returns to Select.
3. With the canvas focused, paste another explanation with **Ctrl+V**. The top left of the card lands at the pointer over the canvas. If the pointer is elsewhere, the first lines appear near the center of the view.
4. Press **A** or **L** and drag from one card to another. The arrow points to the second card. You can link notes to other notes, text excerpts and image crops in either direction.
5. Press **S**. Click to select, drag the body to move, or drag the lower-right grip horizontally to change the width. Text wraps and the height follows the text. Right-click and choose **Note color** for neutral, pale yellow (default), pale blue, pale green or pale pink.
6. **Ctrl+S** commits an open draft and saves. Choose a location on the first save. Use **Ctrl+Shift+O** to open the saved `.ltproj` folder. Double-click a note with Select to resume editing.

![A reopened and revised note linked to the figure and PDF text, with a second note in Turkish](../Images/Editable_Text_Cards.png)

## Editing and history

| Gesture | Result |
| --- | --- |
| Double-click a personal note | Edit from the clicked position |
| Mouse drag, Shift+arrows, Home, End, Ctrl+arrows | Select text or move within it using GTK conventions |
| Ctrl+A, Ctrl+C, Ctrl+X, Ctrl+V | Select all, copy, cut or replace the text selection |
| Ctrl+Z, Ctrl+Shift+Z or Ctrl+Y in the editor | Undo or redo within this draft |
| Esc | Restore the previous text or discard the new draft |
| Ctrl+D on a selected note | Make a separate copy nearby with the same text, size, tags and color, with a fresh ID and no connectors |
| Delete or Backspace outside editing | Delete the selected card and its incident connections |
| Ctrl+Z, Ctrl+Shift+Z or Ctrl+Y on the canvas | Undo or redo canvas changes, including a committed edit as one action |

Typing tool letters in a note enters text. Committing an empty or whitespace-only draft drops a new card or restores the existing one. Use Delete outside editing for deliberate removal. The editor scrolls when a long draft exceeds the view. Pan the canvas with the middle mouse button to read the full committed note. Cards start at 320 canvas units wide and resize between 180 and 1200.

## Clipboard and drag priority

The canvas requests the first usable plain representation in this order — `UTF8_STRING`, `text/plain;charset=utf-8`, `text/plain;charset=UTF-8`, `text/plain`, `COMPOUND_TEXT`, `TEXT`, then `STRING`. It ignores invalid or whitespace-only text and falls back to the existing image paste. A selection offering both text and an image produces a note. HTML alone is ignored. Markup supplied as plain text remains literal. Text copied from a browser, including ChatGPT, needs no special integration.

Inside the editor, paste replaces the selection or inserts at the caret, including whitespace. It never creates another card. Paragraph breaks and UTF-8 symbols are preserved. Rich formatting and embedded images are outside the plain-text editor's scope.

For drag and drop, FluidCore's structured PDF excerpt payload takes precedence and retains its source anchor. File and image drops use the existing image handlers. External plain text becomes a note. This version of the canvas has no private card clipboard format. Ctrl+C for PDF selections is unchanged.

## Storage and compatibility

The [implementation plan](adr/0002-editable-text-cards.md) explains the design. A personal note is an explicit kind of `ExcerptCardNode`. It uses the existing spatial index, undo commands and `GraphEdge` endpoints. A temporary GTK 3 `GtkTextView` owns the draft. Pango supplies wrapping and height for the canvas. Only the active editor requires a GTK widget. Search and Markdown export identify personal notes without a PDF citation.

SQLite schema v1 already allows `TEXT_BOX`. Its `workspace_nodes.title` holds the full UTF-8 body. The same row stores the stable ID, bounds, color and timestamps. No document or source anchor is created. No migration is needed. Existing PDF anchors, annotations and graph links continue to use their original stores.

**Back up projects before using an older build.** Older builds can skip `TEXT_BOX` rows and discard notes and their links on save. Use a note-aware build for subsequent saves. Keep externally referenced PDFs available for rendering crops. Saving the project leaves the PDF itself unchanged. If an annotation companion cannot be read, the app warns and protects the unreadable file. Repair it before adding new PDF ink.

The project uses explicit save and a normal close prompt. Save clears the current undo history. There is no timed draft autosave. A forced exit can lose unsaved work. The canvas currently selects one card at a time. Notes align with other cards but stay out of automatic stacks, whose layout would override note width. Font rounding in GTK can shift a wrap point during editing at some zoom levels.

## Try the AppImage on Linux Mint 22.3 Cinnamon

Use the x86_64 AppImage attached to the fork's **Editable text cards** pre-release. A GitHub Actions build also produces a ZIP containing the AppImage and its SHA-256 file. Extract that ZIP first if you use a workflow artifact. The automatically generated **Source code** archives contain the C++ sources.

Put the AppImage and its matching `.sha256` in a folder together and open that folder in a terminal. Substitute the exact filename if you downloaded a different build.

```bash
image=FluidCore-1.1.8-text-cards.1-x86_64.AppImage
sha256sum -c "$image.sha256" && chmod +x "$image" && "./$image"
```

Alternatively, in Nemo, right-click the AppImage, open **Properties → Permissions**, allow execution as a program, then double-click it. If mounting fails because FUSE is unavailable, run `"./$image" --appimage-extract-and-run` in the same terminal. No administrator rights or installation are needed. The AppImage uses the desktop's fonts and SVG loader. On a minimal Ubuntu installation, the SVG loader is in `librsvg2-common`.

Use a copy of any existing project for testing. Press **T**, click the canvas and type to check that you launched the feature build.

## Build and test on Linux Mint

On Mint 22.3 Cinnamon x86_64, run these commands from the source checkout. The second package group enables the headless tests. Install it before configuring so CMake finds `xvfb-run`.

```bash
sudo apt update
sudo apt install build-essential cmake ninja-build pkg-config libgtk-3-dev \
  libcairo2-dev libpoppler-glib-dev libsqlite3-dev zlib1g-dev
sudo apt install xvfb xauth xdotool dbus-daemon python3-gi gir1.2-gtk-3.0 python3-reportlab
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DFLUIDCORE_BUILD_APP=ON
cmake --build build -j4
ctest --test-dir build --output-on-failure
/usr/bin/python3 ops/scripts/test-editable-text-cards.py build/src/app/fluidcore_app
./build/src/app/fluidcore_app
```

The standalone script runs the real GTK application on an isolated 1500×940 Xvfb display with Adwaita. It generates a synthetic implant-loading PDF, uses xdotool and a mixed-format GTK clipboard, saves and restarts the app, and checks chart pixels, database contents, graph IDs and original PDF bytes. It prints the temporary directory containing the example PDF, project, logs and screenshots. The figures are arbitrary test values. Font or theme changes can affect this coordinate-based test.

## Manual checklist

- [ ] Start without a PDF. Press T, click, type `P S A C H E T`, then paste `ğ Ğ ü Ü ş Ş ı İ ö Ö ç Ç` and `μ σ Δ ± ° × α β ≤ ≥ → N·cm MPa` with a blank line between them.
- [ ] Replace a selection, undo and redo inside the editor, then cancel. Confirm there is no empty card. Repeat and commit. Change the color and test canvas undo.
- [ ] Paste a multiline explanation and then an image-only clipboard on the canvas. Drag external text and a PDF paragraph separately. Only the PDF excerpt should offer a PDF anchor.
- [ ] Link a note to a crop, a paragraph and another note. Try the reverse direction. Move both endpoints, resize a note, pan and zoom. Delete one endpoint, undo and redo. Duplicate a note and verify that its links stay with the original.
- [ ] Save and reopen. Check colors, line breaks, widths, links, PDF crops and ink. Edit again. Close while editing, choose Save and reopen to verify the last change.
- [ ] Open a copy of an older project, add a note, save and reopen. Check legacy annotations, excerpts and connections. Repeat with the desktop's dark theme and display scaling enabled.
