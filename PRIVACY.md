# Privacy

OpenPrintHQ for the desktop has no telemetry, no ads and no account of its own. The project that makes it receives nothing
from it.

## What the app sends, and where

- **To the hub you connect it to:** your sign-in, the plates, projects and settings you send there, and the requests for the
  hub's printers, filaments and pages. The hub is your own OpenPrintHQ installation, or one you chose to use.
- **To GitHub:** a request for the list of releases each time the app starts, and about every hour while "Update by itself" is
  on; the download of a new version; and, at the same times, the list of new filament and printer settings and the files on it that
  are newer than yours. The app asks you once whether it may update by itself, and Preferences, Online has
  the switch. A request says nothing about your computer beyond what any download does: your network address and the program's name.
- **To Microsoft, on Windows, once:** the download of the WebView2 runtime when Windows doesn't have it. The app's web pages
  need it. Windows 11 has it already.
- **To pages you open:** a link to another site opens that site, with that site's own rules. A plugin you install yourself can
  connect where its maker decided.

Nothing in the app connects to a printer or to a printer maker's cloud. The hub does that.

## What stays on the computer

Settings, presets, the connection to the hub, recent files and a log are in the app's own folder:

- Windows: `%APPDATA%\OpenPrintHQ`
- Mac: `~/Library/Application Support/OpenPrintHQ`
- Linux: `~/.config/OpenPrintHQ`

## Removing it

`README.md` says how, under "Remove it". Removing the app leaves that folder, so that a new install finds your settings. Delete
the folder too if you don't want to keep them.
