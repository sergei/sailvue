# SailvuePanel

Premiere Pro (CEP) panel for sailvue projects. Premiere loads it through a symlink in the CEP extensions folder:
`~/Library/Application Support/Adobe/CEP/extensions/SailvuePanel` → this folder.

Buttons:
- **Build First Cut from sailvue...**: fills `01-FIRST-CUT` of the open project from the sailvue manifest
  (see [feature-export-to-adobe-premiere-project.md](../../../design/feature-export-to-adobe-premiere-project.md)).
- **Insert Voiceover**: adds the clips of the selected `60-VOICEOVER` bin (or one of its child bins) to the `voiceover` audio track. Build First Cut does it by itself when the export has a narration.
- **Export sequence markers (.txt)**: writes the sequence markers as `mm:ss name` lines, for a YouTube video description.
- **Refresh panel**: reloads the panel after editing its files.

The ExtendScript side is `jsx/PPRO/Premiere.jsx`. The panel started as Adobe's PProPanel sample; the full
sample, with all its example functions, is kept in `adobe_premiere/examples/SailvuePanel-full` for reference.
