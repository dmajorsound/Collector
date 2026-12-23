# Collector – dmajor tools in one place.

Collector installs and updates the dmajorsound tools – Ahh!, Alfred, Binocular, OLAAF – always in their newest version,
straight from each tool's GitHub release. One small app for macOS and Windows, in the look of the tools.

## How it works

1. On start Collector reads **`tools.json`** from this repository (main branch). A tool added there shows up in every copy of
   Collector, no new Collector version needed. If GitHub can't be reached, Collector uses the copy built into it.
2. For every tool Collector reads the newest release (betas included) from the version list (dmajorsound.com, else the
   `versions` branch, else GitHub's API) and picks this system's installer:
   `…mac.dmg` on macOS, `…win64.exe` on Windows, never an uninstaller.
3. Collector looks what's installed (macOS: package receipts and the plug-in files; Windows: the Inno Setup uninstall entry and
   the files) and marks it: green is up to date, red has an update. Nothing is ticked by itself.
4. **Install** downloads the picked installers and runs them one after the other, silently, with only the picked
   formats and extras:
   - macOS: one script runs `installer -pkg "Install <Tool>.pkg" -applyChoiceChangesXML …` for every tool, started with
     administrator rights once (one password dialog).
   - Windows: Collector starts a second copy of itself with administrator rights (one UAC prompt) that runs the setups with
     `/VERYSILENT /COMPONENTS=…`. Setups without administrator rights (OLAAF) run directly.
5. Right-click a tool: uninstall (with the tool's own uninstaller), what's new, manual.
6. Collector checks this repository's newest release for its own update (footer note, as in the tools).

## Adding a tool

Add an entry to `tools.json` and an icon to `resources/icons/` (256 px PNG):

| key | meaning |
|---|---|
| `id` | short id, a–z, 0–9, dash |
| `name`, `what` | shown in the row |
| `repo` | the GitHub repository under dmajorsound |
| `kind` | `plugin` or anything else (`reaper`) |
| `icon`, `manual` | icon path in this repository, manual address |
| `mac.pkg`, `mac.uninstall` | the packages inside the tool's .dmg |
| `mac.receipt` | package id (plug-ins: + `.vst3` / `.au` / `.clap`) |
| `mac.bundle` / `win.bundle` | plug-in file name without extension |
| `mac.file` / `win.file` | other tools: the file that shows it's installed |
| `formats` | Collector's format → the installer's choice / component |
| `always` | choices that are always on |
| `extras` | extra id → the installer's choices it switches on |
| `win.appid` | Inno Setup AppId (uninstall key `<appid>_is1`) |
| `win.admin` | the setup needs administrator rights |
| `win.visible_with` | with these extras the setup shows its own pages instead of running silently |
| `remove_old` | old files a newer version no longer has: `folder` (only `/Library/Application Support/dmajorsound/<tool>` or `%PROGRAMDATA%\dmajorsound\<tool>`), `files` (names in it), `receipts` (macOS package ids to forget), `since` (only when the version installed is this or newer). After the tool's installer ran without an error, Collector removes those still there. Alfred uses it for the Restore/Sidon models it had until 0.54 |

The build checks `tools.json`. A push that only changes `tools.json` doesn't build a new Collector.

## Building

GitHub builds Collector (Actions → Build). "Run workflow" with a tag (e.g. `v1.0`) publishes `Collector_<version>_mac.dmg` and
`Collector_<version>_win64.exe` as a release. Installer art: `python3 tools/make_installer_art.py`.
On Linux (not shipped) `q_snapshot` draws the window into PNG files to check the layout.

Fonts: Mulish and Red Hat Mono, SIL Open Font License (`resources/fonts`).
