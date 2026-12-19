#!/usr/bin/python3
"""Exercise the actual GTK app under Xvfb, with no existing user documents.

Run /usr/bin/python3 ops/scripts/test-editable-text-cards.py build/src/app/fluidcore_app [output-parent]
Requires xvfb, xauth, xdotool, dbus-daemon, python3-gi, gir1.2-gtk-3.0 and python3-reportlab.
"""

from contextlib import closing, contextmanager
import os
from pathlib import Path
import sqlite3
import subprocess
import sys
import tempfile
import time

# Keep input simulation, the clipboard and GTK settings on a private display.
if __name__ == "__main__" and not os.environ.pop("FLUIDCORE_TEST_DISPLAY", None):
    if not __debug__:
        sys.exit("Run without -O so test assertions are enabled")
    if len(sys.argv) not in (2, 3):
        sys.exit(__doc__)
    app = Path(sys.argv[1]).resolve(strict=True)
    parent = sys.argv[2] if len(sys.argv) == 3 else None
    out = Path(tempfile.mkdtemp(prefix="fluidcore-", dir=parent)).resolve()
    print(f"GUI test artifacts in {out}", flush=True)
    os.environ.update(FLUIDCORE_TEST_DISPLAY="1", HOME=str(out), XDG_CACHE_HOME=str(out / ".cache"),
                      XDG_CONFIG_HOME=str(out / ".config"), XDG_DATA_HOME=str(out / ".local"),
                      GDK_BACKEND="x11", GDK_SCALE="1", GDK_DPI_SCALE="1", LC_ALL="C.UTF-8",
                      GTK_USE_PORTAL="0", GSETTINGS_BACKEND="memory", GTK_THEME="Adwaita")
    os.execvp("xvfb-run", ["xvfb-run", "-a", "-s", "-screen 0 1500x940x24",
                          "dbus-run-session", "--", sys.executable, __file__, str(app)])

import gi

gi.require_version("Gtk", "3.0")
gi.require_version("Gdk", "3.0")
gi.require_version("GdkX11", "3.0")
from gi.repository import Gdk, GdkX11, GLib, Gtk
from reportlab.pdfgen.canvas import Canvas


def synthetic_pdf(path):
    """Fixed page size keeps the chart in the crop rectangle at 100% zoom."""
    pdf = Canvas(str(path), pagesize=(500, 640), invariant=True)
    pdf.setTitle("Implant loading | Synthetic example")

    def label(x, y, value, size=12, color="#1a3646", font="Helvetica"):
        pdf.setFillColor(color)
        pdf.setFont(font, size)
        pdf.drawString(x, y, value)

    label(42, 593, "BIOMECHANICS     /     SYNTHETIC EXAMPLE", 10, "#117d77", "Helvetica-Bold")
    label(42, 550, "How load angle affects implant stress", 25, font="Times-Bold")
    label(42, 518, "We compare peak stress for three loading directions at a single")
    label(42, 501, "implant site. All values in this example are simulated for testing.")
    label(82, 439, "Peak stress (MPa)", 13, font="Helvetica-Bold")
    for i in range(4):
        label(85, 278 + i * 40, str(i * 20), 10)
        pdf.setStrokeColor("#c6d6d9")
        pdf.line(106, 282 + i * 40, 407, 282 + i * 40)
    for i, value in enumerate((23, 36, 54)):
        x = 126 + i * 102
        pdf.setFillColor(("#70c1b8", "#169388", "#1e5274")[i])
        pdf.rect(x, 282, 58, 2 * value, stroke=0, fill=1)
        label(x + 21, 289 + 2 * value, str(value), 12, font="Helvetica-Bold")
        label(x + 18, 260, f"{i * 15}°")
    label(82, 227, "Figure 1. Peak stress by loading angle.", 12, font="Times-Italic")
    label(42, 163, "Interpretation", 17, font="Times-Bold")
    label(42, 136, "The highest peak occurs at 30°. This illustration uses arbitrary")
    label(42, 119, "values and is intended only to test the document workflow.")
    pdf.save()


def xdotool(*args):
    return subprocess.check_output(["xdotool", *map(str, args)], text=True, timeout=12).strip()


def key(*keys):
    xdotool("key", "--delay", 80, *keys)


def focus(title):
    win = xdotool("search", "--sync", "--onlyvisible", "--name", title).splitlines()[0]
    xdotool("windowfocus", win, "sleep", 0.2)
    return win


def drag(x1, y1, x2, y2):
    # GTK starts document DnD only after the pointer passes the drag threshold.
    args = ["mousemove", x1, y1, "mousedown", 1, "sleep", 0.08]
    for i in range(1, 11):
        x = round(x1 + (x2 - x1) * i / 10)
        y = round(y1 + (y2 - y1) * i / 10)
        args.extend(["mousemove", x, y, "sleep", 0.04])
    xdotool(*args, "sleep", 0.12, "mouseup", 1, "sleep", 0.2)


def paste(text):
    # Offer competing formats as a browser would. Only UTF-8 should be inserted.
    owner = Gtk.Invisible()
    formats = {"text/html": b"<b>Wrong format</b>", "UTF8_STRING": text.encode()}
    for mime in formats:
        Gtk.selection_add_target(owner, Gdk.SELECTION_CLIPBOARD, Gdk.Atom.intern(mime, False), 0)

    def provide(_owner, data, _info, _time):
        target = data.get_target()
        data.set(target, 8, formats[target.name()])

    owner.connect("selection-get", provide)
    if not Gtk.selection_owner_set(owner, Gdk.SELECTION_CLIPBOARD, Gdk.CURRENT_TIME):
        raise RuntimeError("Could not own the test clipboard")
    key("ctrl+v")
    loop = GLib.MainLoop()
    GLib.timeout_add(450, loop.quit)
    loop.run()
    owner.destroy()


def capture(name):
    time.sleep(0.4)
    pixbuf = Gdk.pixbuf_get_from_window(Gdk.get_default_root_window(), 0, 0, 1500, 940)
    pixbuf.savev(name + ".png", "png", [], [])


HEADING = "Peak stress at the implant"
EXPLANATION = ("The stress rises with loading angle.\n\n"
               "0° → 23 MPa\n15° → 36 MPa\n30° → 54 MPa\n\n"
               "Δσ = 31 MPa. Could bending explain this increase?")
CHECKLIST = "Sonraki adım\nAçılı yükleme için ağ yoğunluğunu ve sınır koşullarını kontrol et."
REVISION = "Check the mesh."


def read_project(project, *, with_excerpt=False):
    uri = (project / "project.db").as_uri() + "?mode=ro"
    with closing(sqlite3.connect(uri, uri=True)) as db:
        db.row_factory = sqlite3.Row
        nodes = db.execute("SELECT * FROM workspace_nodes").fetchall()
        edges = db.execute("SELECT edge_id, source_node_id, target_node_id FROM graph_edges").fetchall()
        anchors = {a["node_id"]: a for a in db.execute("SELECT * FROM source_anchors")}
        assert not db.execute("PRAGMA foreign_key_check").fetchall()
    assert len(nodes) == (4 if with_excerpt else 3), [dict(n) for n in nodes]
    crop, = [n for n in nodes if n["node_type"] == "IMAGE_CLIP"]
    notes = [n for n in nodes if n["node_type"] == "TEXT_BOX"]
    pasted, = [n for n in notes if n["title"] == CHECKLIST]
    note, = [n for n in notes if n["title"] != CHECKLIST]
    targets = {crop["node_id"]}
    if with_excerpt:
        excerpt, = [n for n in nodes if n["node_type"] == "TEXT_EXCERPT"]
        targets.add(excerpt["node_id"])
        assert "three loading directions" in anchors[excerpt["node_id"]]["raw_text_content"]
    assert anchors.keys() == targets
    assert all(not a["doc_id"].startswith("assets/images/") for a in anchors.values())
    assert len(edges) == len(targets)
    assert {tuple(e)[1:] for e in edges} == {(note["node_id"], target) for target in targets}
    # GTK sizes the reader pane differently with different system fonts.
    # Compare positions relative to the pointer paste at (728, 650) at 1x.
    # Both cards must have moved by their drag deltas before the paste.
    for card, x, y in ((note, 1090 + 40, 250 + 104), (crop, 665 - 28, 205 + 63)):
        assert abs(card["pos_x"] - pasted["pos_x"] - (x - 728)) < 4
        assert abs(card["pos_y"] - pasted["pos_y"] - (y - 650)) < 4
    return note, crop, next(e for e in edges if e["target_node_id"] == crop["node_id"])


def create(win, pdf):
    # Start a clean project to remove built-in demo cards.
    key("ctrl+n", "ctrl+o")
    focus("Open PDF Document")
    key("ctrl+l")
    xdotool("type", "--delay", 12, str(pdf))
    xdotool("sleep", 0.3, "key", "Return", "sleep", 0.75, "windowfocus", win)
    key("c")
    drag(113, 283, 478, 545)
    drag(290, 380, 665, 205)
    key("Escape", "t")
    xdotool("mousemove", 1090, 250, "click", 1)
    xdotool("type", "--delay", 15, HEADING)
    key("Return")
    xdotool("type", "placeholder")
    key("shift+Home")
    paste(EXPLANATION)
    key("ctrl+z", "ctrl+shift+z")
    capture("editing")
    key("ctrl+Return", "a")
    drag(1220, 285, 860, 355)  # personal note to PDF figure
    key("s")
    drag(1220, 285, 1260, 389)
    drag(860, 355, 832, 418)
    xdotool("mousemove", 728, 650, "click", 1)
    paste(CHECKLIST)
    xdotool("mousemove", 787, 684, "click", 1)
    key("Delete", "ctrl+z", "t")
    xdotool("mousemove", 650, 830, "click", 1)
    key("Escape", "ctrl+s")
    focus("Save Project As")
    key("Return")
    xdotool("sleep", 0.65, "windowfocus", win)
    capture("connected")


def revise(note, project):
    capture("reopened")
    # The third bar is 58 x 108 pixels at 1x. Check the PDF pane and crop
    # independently so a surviving database row with a blank tile fails.
    for start, end in ((0, 600), (600, 1500)):
        pane = Gdk.pixbuf_get_from_window(Gdk.get_default_root_window(), start, 105, end - start, 795)
        assert pane.get_pixels().count(bytes.fromhex("1e5274")) > 4000, "missing chart"
    # Card origin was moved to (1130, 354) on the 1x display.
    hx, hy = round(1130 + note["width"] - 6), round(354 + note["height"] - 6)
    xdotool("mousemove", 1200, 394, "click", 1, "sleep", 0.3)
    drag(hx, hy, hx - 64, hy)
    xdotool("mousemove", 1200, 394, "click", "--repeat", 2, "--delay", 90, 1)
    key("ctrl+a")
    xdotool("type", "discard")
    key("Escape")
    xdotool("sleep", 0.35, "mousemove", 1200, 394, "click", "--repeat", 2, "--delay", 90, 1)
    key("ctrl+a", "ctrl+c")
    assert Gtk.Clipboard.get(Gdk.SELECTION_CLIPBOARD).wait_for_text() == note["title"]
    key("ctrl+x", "ctrl+v", "ctrl+End", "Return")
    xdotool("type", "--delay", 15, REVISION)
    xdotool("mousemove", 803, 170, "click", 1)  # outside commit
    key("ctrl+s")
    capture("revised")

    # Duplicating a linked note copies its style and text, with a fresh ID
    # and no edges. Delete the still-selected copy before the next save.
    xdotool("mousemove", 1200, 394, "click", 1)
    key("ctrl+d", "ctrl+s")
    xdotool("sleep", 0.3)
    with closing(sqlite3.connect((project / "project.db").as_uri() + "?mode=ro", uri=True)) as db:
        first, second = db.execute(
            "SELECT node_id, pos_x, width, color FROM workspace_nodes WHERE title=? ORDER BY pos_x",
            (note["title"] + "\n" + REVISION,)).fetchall()
        assert first[0] == note["node_id"] and second[0] != first[0]
        assert second[1] > first[1] and second[2:] == first[2:]
        assert db.execute("SELECT COUNT(*) FROM graph_edges").fetchone() == (1,)
    key("Delete")

    # A selection dragged from the reader must retain its PDF anchor.
    key("s")
    drag(83, 221, 439, 255)
    drag(229, 233, 1128, 126)
    key("Escape", "a")
    drag(1219, 429, 1197, 165)
    key("s", "ctrl+s")
    capture("text-link")


@contextmanager
def launch(app, source):
    with open(source.stem + ".log", "w") as log:
        proc = subprocess.Popen([app, source], stdout=log, stderr=subprocess.STDOUT)
    try:
        win = focus("^FluidCore$")
        xdotool("windowsize", win, 1500, 940, "windowmove", win, 0, 0, "sleep", 0.65)
        yield win
        # Send WM_DELETE_WINDOW to GTK, even without a window manager.
        display = Gdk.Display.get_default()
        GdkX11.X11Window.foreign_new_for_display(display, int(win)).destroy()
        display.sync()
        status = proc.wait(timeout=8)
        assert status == 0, (status, Path(source.stem + ".log").read_text()[-2000:])
    except Exception:
        capture(source.stem + "-failed")
        raise
    finally:
        if proc.poll() is None:
            proc.terminate()
            proc.wait(timeout=5)


def main():
    os.chdir(Path.home())
    pdf = Path.cwd() / "example.pdf"
    project = Path.cwd() / "Research-Synthesis.ltproj"
    synthetic_pdf(pdf)
    original = pdf.read_bytes()
    with launch(sys.argv[1], pdf) as win:
        create(win, pdf)
    before, crop, edge = read_project(project)
    assert before["title"] == HEADING + "\n" + EXPLANATION, before["title"]
    with launch(sys.argv[1], project):
        revise(before, project)
    after, restored, link = read_project(project, with_excerpt=True)
    assert after["node_id"] == before["node_id"] and restored["node_id"] == crop["node_id"]
    assert link == edge
    assert after["title"] == before["title"] + "\n" + REVISION, after["title"]
    assert after["width"] < before["width"] and after["height"] > before["height"]
    assert original == pdf.read_bytes()
    print("Passed GTK note, crop, clipboard, edit, resize and connector round trip")


if __name__ == "__main__":
    main()
