# Kitwerk

Makes drum kits (`.eldrum`) for the Subtracks machine of the Elektron Tonverk, and sliced instruments (`.elmulti`) for its Multi Player.

## Build

    cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
    cmake --build build -j10

JUCE is taken from `../../tracktion_engine/modules/juce`; use `-DKITWERK_JUCE_DIR=...` for another one.

Test (needs a new, empty folder): `Kitwerk --selftest <folder> [kit.eldrum]`

## Release (macOS)

    ./release.sh              # build, sign, notarize, staple -> dist/Kitwerk-<version>-macOS.zip
    ./release.sh --sign-only  # build and sign, no notarization
    ./release.sh --no-build   # sign and notarize the existing build

## Release (Windows)

GitHub Actions (`.github/workflows/windows.yml`) builds, tests and packages every push to `main`:
the installer and a portable zip are under Artifacts on the run's page. Neither is code-signed.

To publish them as a GitHub release, tag the version that is in `CMakeLists.txt`:

    git tag v0.1.0 && git push origin v0.1.0

## Use

- **Card**: found by itself when the Tonverk is in USB disk mode. Or click the card button and choose a folder.
- **Browser**: click = hear, double-click = put on the selected pad / open the kit, drag to a pad or the slicer. Drop a folder from the Finder on it to show that folder.
- **Pads**: click or keys 1-8. More than one sample on a pad = round robin,
  in the order chosen below the list: FORWARD, PING-PONG, REVERSE, RANDOM or RANDOM NO REPEAT.
- **Slicer**: double-click = cut, drag a cut = move, right-click or double-click a cut = delete.
  Drag END = where the last slice stops, the rest is not used. Right-click or double-click END = back to the end of the sample.
  Click a slice = select it, PLAY or the space bar = hear it (or the whole sample), again = stop. The SLICE arrows select and play one after the other; ALL = the whole sample.
  Holding a slice number plays it too.
  Drop files on the waveform = add them at END, each one a new slice. On the bars above or below it = replace.
  REMOVE empties the slicer; the files stay.
  DIVIDE writes `name-1.wav`, `name-2.wav`... DIVIDE > PADS also fills the empty pads.
  With more than 8 slices it becomes DIVIDE > MULTI: an instrument named after the sample, one slice per key from C3 (note 60) up.
- **Multi**: the tab next to PADS lists the instrument just made, each note with its sample. Click a row or use the up / down keys = hear it.
- **Undo**: Cmd+Z, redo Cmd+Shift+Z (Windows: Ctrl), or the buttons: pads, settings, name, cuts, dropped files. Files already written to the card stay there.

## What goes on the card

- `User/Drum Sets/<kit>.eldrum`
- `User/Multi-sampled Instruments/<sample>/`: `<sample>.elmulti` and its slices, `<sample>-000-060-c3.wav`...
  If another instrument has that name, `<sample>_2`. Nothing is overwritten.
- `User/Single Samples/kitwerk/`: slices, and samples that were not on the card. Nothing there is ever overwritten.
- `.eldrum` has no volume, pan, tune or reverse. A pad that uses them gets a rendered copy of its sample.
  The settings are kept as `# kitwerk-` comments in the kit, so they can still be changed later.
