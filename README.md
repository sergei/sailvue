# Sailvue 

## Overview 
Sailvue prepares sailing race videos from Insta360 footage and boat instrument data:
- Plays the Insta360 360° video next to the race map, reprojected to a flat view, in sync with the GPS track.
- Syncs the camera clock to the instruments, by the start gun or by a tack.
- Finds the start, the mark roundings, the finish, the tacks and gybes and the surfs ("Auto chapters"), from the race results, the course GPX and the instruments. The GUI allows the user to edit them, delete them and add new ones.
- Renders the instrument data as graphic overlays for every clip of the race:
  - Polar diagram overlay
  - Rudder angle and autopilot control overlay
  - Numerical readings of some instruments
  - During the start the race timer is shown
- Makes pilot clips, and exports an Adobe Premiere Pro project with the clips, overlays, pilot clips and chapter markers, ready to edit.
- "Make video..." goes through all the steps in order, from the marks to the narration's voices, and says which are better done again after a change.

## Inputs
- Insta360 360° videos (`.insv`), with the LRV proxy files the camera writes next to them.
- NMEA2000 data collected by [YDVR recorder](https://yachtdevicesus.com/products/voyage-recorder-ydvr-0), or Expedition logs.

## Installation 
- This [GiHub Action](https://github.com/sergei/sailvue/actions/workflows/cmake-single-platform.yml) creates Mac installer DMG file
- These files can be downloaded from [Releases page](https://github.com/sergei/sailvue/releases)
- No binaries are available for Linux or Windows 

## Support 
No support is offered whatsoever, it's my pet project to create videos for Javelin and Sun Dragon.

## Screenshots

### Overview
![Screenshot](docs/sailvue-screen-1.png)
### Options dialog
![Screenshot](docs/sailvue-screen-2.png)

## Some videos created by sailvue 
 - [Three Bridges Fiasco](https://youtu.be/7mJTKAoThuE)
 
## Acknowledgements
The NMEA 2000 PGN definitions and parser come from [CANboat](https://github.com/canboat/canboat) (Apache License 2.0). 
I'm super grateful to these guys for making this possible.
