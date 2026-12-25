# OpenPrintHQ for the desktop

A slicer for one [OpenPrintHQ](https://github.com/norjms/openprinthq) hub. It slices on your computer and sends the plates
to the hub's queue. It is made from [OrcaSlicer](https://github.com/OrcaSlicer/OrcaSlicer) 2.6 and keeps its slicing, profiles
and layout.

What differs from OrcaSlicer:

- The printer list is your hub's printers, by the names you gave them. The filament list fills from what they have loaded.
- **Send to hub** takes the place of Print. Nothing in the app talks to a printer.
- The Hub tab takes the place of the Device tab, and there are no other clouds to sign in to.
- Projects open from and save to the hub, or this computer.
- It has its own name, settings folder (`OpenPrintHQ`) and link type (`openprinthq://`), and lives beside OrcaSlicer without
  touching it.

G-code and project files still name OrcaSlicer as their generator, because printers and other programs check for it.

## Where things are

- `src/slic3r/GUI/OpenPrintHQ/`: the hub client, windows and pages' app side. Hooks in OrcaSlicer's own files are kept small.
- `resources/web/openprinthq/`: the windows themselves.
- `src/libslic3r/OpenPrintHQ/`: the setup code.
- `scripts/openprinthq/`: the colors, for use again after taking in a new OrcaSlicer.

Build it as OrcaSlicer is built (`README-OrcaSlicer.md`).

## License

AGPL-3.0, as OrcaSlicer is (`LICENSE.txt`). OrcaSlicer is by SoftFever and its contributors, and builds on Bambu Studio,
PrusaSlicer and Slic3r.
