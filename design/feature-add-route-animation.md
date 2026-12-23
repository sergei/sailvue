# Route animation

## Add two new menu entries 
- Import route from GPX
- Make route animation

### Import route from GPX
When a user selects this menu entry, the application will prompt the user to select a GPX file containing multipe routes and multiple waypoints.
User then asked the question what route was sailed and waht waypoint was the start (the routes themselves don't include the start waypoint)

### Make route animation
When the user selects this menu entry, the application will create the clip that shows this route animation. 

## Decisions to make 
- What map provider to use?
  - User has RNC and ENC charts local on the computer
  - Is it possible to download Google Maps charts?
- How user will control the crop and orienation of the map

## Decisions made
- Map: 2D top-down satellite imagery from **USGS The National Map** (`USGSImageryOnly`, includes NAIP). Public domain, no key, US only, zoom up to 16. Credit "Imagery: USDA, USGS The National Map" is drawn on every frame.
  - Google tiles are out: the Map Tiles API forbids offline use and allows videos only as short promos. Google Earth Studio needs a manual render step in the browser.
  - Esri World Imagery and Mapbox may work worldwide, but their terms say nothing clear about published video. `MapSource` leaves room for another source later.
  - Local RNC/ENC charts: not now (RNC needs GDAL, ENC needs a chart renderer).
- Crop and orientation: the whole course plus a 15% margin, fitted to 16:9. The user picks which true bearing points up (0 = north up) and sees a preview of the first frame.

## Done
**Import route from GPX** (part of File > New Project and File > Project settings since 2026-12-22)
- `navcomputer/GpxRoute`: reads `<rte>/<rtept>` and `<wpt>` with QXmlStreamReader. `SailedRoute` is the start waypoint followed by the route's points; the start is not added twice if the route already begins there.
- `ProjectSettingsDialog.qml`: choose the GPX file, the route sailed and the start waypoint, together with the footage, logs and race info folders. The file is optional and can be chosen, changed or cleared later.
- The GPX file's path is saved as `gpxPath`, so the dialog can offer its routes again. The route is imported again only when the file, route or start was changed there: importing puts moved marks back to their GPX positions.
- The route is saved in the project JSON under an optional `route` key (points plus the animation's duration and rotation). Old projects open without it.
- The map shows the route as a yellow line with labelled marks.

**Route animation** (a step of [Make video](feature-make-video.md), once the project has a route)
- `RouteAnimationPage.qml`: duration (default 15 s), "up is" bearing, a preview of the first frame that updates as the values change, then Render to the project's folder.
- `movie/MapSource`: Web Mercator tile maths, tiles cached in the app's cache folder (`~/Library/Caches/.../map-tiles`), downloaded 6 at a time. Missing tiles (offline, outside the US) are drawn as plain water and reported.
- `movie/RouteAnimationMaker`: one mosaic is fetched for the whole clip, at about one map pixel per output pixel in the close-up. The imagery is darkened and desaturated a little, with a vignette. Timeline: whole course (10%), zoom to the start (12%), fly along the legs at constant speed with the camera following the boat (63%), zoom out (10%), hold on the whole course (5%).
- Overlay: dashed course, sailed part in yellow, marks (yellow once rounded), boat triangle pointing along its leg, route name with leg count and total distance, current leg "Leg n/N A → B" with distance (nm) and magnetic bearing (WMM).
- 1920×1080, 30 fps, ProRes 4444 like the other clips, written to `<produce>/30-ROUTE/route.mov` (through a `.part` file, so a stopped render never leaves a clip that looks complete). Rendering again replaces the clip.
- Export to Adobe Premiere Pro makes the route clip if it is missing or out of date, and lists it in the manifest as `route`. Build First Cut puts it on V1 after the template's intro, before the camera clips, in bin `10-FOOTAGE/30-ROUTE`.

**Tests** (`test_gpx_route.cpp`, `test_route_animation.cpp`)
- GPX parsing, start handling, JSON round trip, distance and bearing; tile maths; missing tiles; frames, a full render and a stopped render.
- The renders use the tiles in `test/data/route/tiles`, so they run without network. Fetch them again with `SAILVUE_FETCH_TILES=1`. Frames are written to `test/overlays_route` for a visual check.

**Tidal currents** (see "Currents animation" in `design/feature-race-animation.md` for the data and the particles)
- The same "Tidal currents" section as the race tracks dialog, saved with the route as `animation.currents`.
- The route clip has no race time, so it takes the currents a boat would meet leaving at the gun (the start
  chapter of the current race) and making 5 kn VMC along the course: the gun while the camera shows the course
  and zooms in, the boat's time at 5 kn while it flies along the legs, its finish time in the zoom out.
  Without a start chapter there are no currents, and the dialog says so.
- The particles stay on the water as the camera pans and zooms; new ones appear wherever it looks.

## Later (separate features)
- A worldwide imagery source.
