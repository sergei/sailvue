# SailvuePanel (full example)

A reference copy of SailvuePanel as it was before the cleanup: Adobe's PProPanel sample with all its
example buttons and ExtendScript functions, plus the Sailvue section, including the marker round trip
(Import/Export Sailvue markers).

It is kept only as an example of Premiere Pro's scripting API. It is **not installed**: Premiere loads
`adobe_premiere/extensions/SailvuePanel` (through the symlink in the CEP extensions folder), never this
folder. Its bundle id is `com.adobe.SailvuePanelExample` and its menu name `SailvuePanel (example)`, so
it cannot clash with the real panel even if it is installed by mistake.
