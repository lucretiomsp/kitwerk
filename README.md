# Kitwerk

Makes drum kits (`.eldrum`) for the Subtracks machine of the Elektron Tonverk.

## Build

    cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
    cmake --build build -j10

JUCE is taken from `../../tracktion_engine/modules/juce`; use `-DKITWERK_JUCE_DIR=...` for another one.

Test (needs a new, empty folder): `Kitwerk --selftest <folder> [kit.eldrum]`

## Release (macOS)

    ./release.sh              # build, sign, notarize, staple -> dist/Kitwerk-<version>-macOS.zip
    ./release.sh --sign-only  # build and sign, no notarization
    ./release.sh --no-build   # sign and notarize the existing build

## Use

- **Card**: found by itself when the Tonverk is in USB disk mode. Or click the card button and choose a folder.
- **Browser**: click = hear, double-click = put on the selected pad / open the kit, drag to a pad or the slicer.
- **Pads**: click or keys 1-8. More than one sample on a pad = round robin.
- **Slicer**: click = cut, drag = move, right-click or double-click a cut = delete, hold a slice number = hear it.
  DIVIDE writes `name-1.wav`, `name-2.wav`... DIVIDE > PADS also fills the empty pads.

## What goes on the card

- `User/Drum Sets/<kit>.eldrum`
- `User/Single Samples/kitwerk/`: slices, and samples that were not on the card. Nothing there is ever overwritten.
- `.eldrum` has no volume, pan, tune or reverse. A pad that uses them gets a rendered copy of its sample.
  The settings are kept as `# kitwerk-` comments in the kit, so they can still be changed later.
