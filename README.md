# OpenPrintHQ for the desktop

A slicer for one [OpenPrintHQ](https://github.com/norjms/openprinthq) hub. It slices on your computer and sends the plates
to the hub's queue.

**This is a changed OrcaSlicer.** It is made from [OrcaSlicer](https://github.com/OrcaSlicer/OrcaSlicer) 2.6 and keeps its slicing,
profiles and layout. OrcaSlicer's makers have no part in it: report problems with it here, not there.

What differs from OrcaSlicer:

- The printer list is your hub's printers, by the names you gave them. **Sync filament** matches your project's colors to what
  the printer has loaded, or overwrites the filament list with it.
- Picking a printer sets the plate up for the nozzles it has, a nozzle rack's too. **Send to hub** checks their sizes and flow
  types before anything is sent.
- **Send to hub** maps filaments to spools and asks for the print's settings the way OrcaSlicer's own window does, from what the
  hub's printers report: AMS units, external spools, a hotend rack, or the toolheads of a printer like the Snapmaker U1.
- Filaments added on the hub's Filament page are system filaments here, for every printer the hub has.
- Polymaker's filaments are there for the Bambu Lab H2C, H2D, H3C and P3C, the Prusa MK4S and the Snapmaker U1, at every nozzle size
  the material suits.
- The plate picker knows build plates by other makers, with the bed temperatures their makers give. Each filament's settings list
  them under **Bed temperature**, where you can put in your own numbers.
- **Send to hub** takes the place of Print. Nothing in the app talks to a printer.
- The Hub tab takes the place of the Device tab, and there are no other clouds to sign in to.
- Projects open from and save to the hub, or this computer.
- It has its own name, settings folder (`OpenPrintHQ`) and link type (`openprinthq://`), and lives beside OrcaSlicer without
  touching it.

G-code and project files still name OrcaSlicer as their generator, because printers and other programs check for it.

## Install

Downloads are on the [releases page](https://github.com/norjms/openprinthq-slicer/releases): a disk image for Macs with Apple
silicon, an installer for 64-bit Windows and an AppImage for 64-bit Linux. The app looks there for a new version each time it
starts, and refuses one that isn't signed with the project's own key. It asks once whether it may update by itself. With that
on, it installs a new version when nobody has used the app for a while, and opens your project again. With it off, you
choose: now, at a set time, or skip it. Preferences, Online, Updates has the switch, and which versions you get: **Release**
(1.0.0), **Beta** (0.2.0) or **Nightly** (0.1.7).

- **Mac:** open the disk image and drag the app to Applications. It is signed, and checked by Apple.
- **Windows:** the installer is signed by this project, not by a publisher that Microsoft knows, so Windows warns about it. When it says
  that it protected your PC, press **More info** and then **Run anyway**. [CODE_SIGNING.md](CODE_SIGNING.md) says how to check the file first.
- **Linux:** allow the file to run (`chmod +x`), then open it. It adds itself to the menu. It needs a distribution from 2024 or
  later, such as Ubuntu 24.04, Fedora 39 or Debian 13, with WebKitGTK 4.1, and says what to install when that is missing.

## Remove it

- **Windows:** Settings > Apps > Installed apps > OpenPrintHQ > Uninstall.
- **Mac:** drag OpenPrintHQ from Applications to the Trash.
- **Linux:** delete the AppImage. Its menu entry is `com.openprinthq.desktop.desktop` in `~/.local/share/applications`.

Your settings stay in the app's own folder. [PRIVACY.md](PRIVACY.md) says where that is, and what the app sends where: to your
hub, and to GitHub to look for a new version.

## Code signing policy

Betas and Releases are signed with the project's own certificate from version 0.2.0 on. [CODE_SIGNING.md](CODE_SIGNING.md) has its
fingerprint, the steps to check a download, and what is signed by whom. [docs/openprinthq/PARTS.md](docs/openprinthq/PARTS.md)
lists every part and its license.

## Where things are

- `src/slic3r/GUI/OpenPrintHQ/`: the hub client, windows and pages' app side. Hooks in OrcaSlicer's own files are kept small.
- `resources/web/openprinthq/`: the windows themselves.
- `src/libslic3r/OpenPrintHQ/`: the setup code, and the hub's filaments as a vendor of system profiles.
- `resources/openprinthq/build_plates.json`: build plates by other makers, with the bed temperatures their makers give and the page
  each comes from; `src/libslic3r/BuildPlates.*` puts them in the sliced file.
- `scripts/openprinthq/`: the colors, for use again after taking in a new OrcaSlicer, and `release.py` and `sign_windows.sh`, which sign a
  release. `certificate/` has the certificate's public half.

Build it as OrcaSlicer is built (`README-OrcaSlicer.md`). Each build starts from OrcaSlicer's current nightly:
`docs/openprinthq/BUILD.md`.

## License

AGPL-3.0, as OrcaSlicer is (`LICENSE.txt`). OrcaSlicer is by SoftFever and its contributors, and builds on Bambu Studio,
PrusaSlicer and Slic3r.
