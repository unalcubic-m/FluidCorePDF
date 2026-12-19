# Editable text cards — implementation plan

## Context

The GTK canvas already gives excerpt cards stable IDs, indexed bounds, resize handles,
undoable movement and graph edges. PDF text and images carry source anchors. The
plain-text drop fallback invents a source, canvas paste only handles images, and the
stack title editor is a single-line popover. The SQLite schema already permits TEXT_BOX.

## Decision

1. Add an explicit personal note variant to the existing card. Store its UTF-8 body in
   the TEXT_BOX row's title field with no source anchor. Reuse bounds, color, tags and ID.
   Distinguish notes in search and Markdown. Keep the engine independent of GTK.
2. Implement a one-shot T tool and a native GtkTextView overlay. Share Pango layout
   metrics with painting and width reflow. Keep drafts and editing history local until
   commit, including before saving or closing. Commit through the workspace undo stack.
3. Route plain clipboard text and external text drops through the same note creation
   path. Preserve structured PDF drops and raster ingestion. Reuse the existing graph,
   selection, deletion, movement and spatial index.
4. Test storage compatibility, Unicode, layout, editing, gestures and graph history.
   Run the full GTK build and CTest suite, then exercise a synthetic paper under Xvfb.

## Consequences

No schema migration is required. Older binaries skip TEXT_BOX rows and may lose
notes if they resave the project. Document this and the Linux workflow before delivery.
