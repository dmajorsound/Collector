# Collector – working notes for Claude

Collector installs and updates Bernd's dmajorsound tools (Ahh!, Alfred, Binocular, OLAAF) from their GitHub
releases. One JUCE app for macOS (Universal) and Windows. Concept and all decisions: project doc
`claude/collector_konzept.md` (project "Software"). How it works and how to add a tool: `README.md`.

## Working with Bernd
- He is an audio post professional and teacher, not a programmer. Talk to him in German, plainly; app text is
  American English.
- **Ask before building** when there are open decisions. **Before every push, show a visual** of the change
  (render with `q_snapshot`, see below) and wait for his OK.
- After every release, post the **direct download links** (.dmg and .exe) in the chat.
- Look: white light mode (never gray surfaces, never beige), dark mode, fonts Mulish + Red Hat Mono, no
  "AI-looking" design. Check every change for overlapping text/graphics.
- Comment the code clearly.
- **Reasons go into the code** (Bernd, 2026-12-16): every idea, decision and reason as a short comment directly above
  the code it is about: why the feature was built, why it is solved this way, which alternative was rejected and why.
  Name the date and the occasion (wish, bug, PR), e.g. `// Why (2026-12-14, Bernd's wish, Collector 1.7, PR #2): ...`.
  When you change code, update its reason comments - never delete them. Code without a reason: add what notes,
  the concept, commits and PRs tell; never invent a reason.
- **Clean code, always** (Bernd, 2026-12-23: "pay attention to this in general when coding"): clean, sensible
  object-oriented and structured code, easy to read; one job per class and file; nothing obsolete (unused lines,
  variables, assignments) and nothing written twice; look for simplifications and speed on the way. A clean-up doesn't
  change what the app does or looks like - compare the pictures before and after; name every bug fixed on the way.
- Changes to the tools themselves (Ahh!, Alfred, …) belong in their own chats/repos, not here.

## Layout
- `src/` app: `Catalog` (tools.json + versions), `Installed` (what's on the computer), `Runner` (downloads and
  installs; macOS script, Windows elevated helper), `Detector` (looks at the computer in the background),
  `SelfUpdate`, `Model` (what is known and picked, the plan for the Runner - no drawing), `MainComponent` (the window:
  workers, layout, mouse), `MainPaint` (draws it), `MainSizes` (its sizes), `Look` (colors, fonts, buttons, bars),
  `LogView` + `ErrorLog` (the problem log), `Net`, `Util`. New source files go into the lists in CMakeLists.txt
  (`Q_WORK` without a window, `Q_WINDOW` with). Namespace `q` and some `Q_` names are left from the old name Q.
- `tools.json` – the tool list Collector reads from `main` on every start (no new build needed for a new tool).
- `.github/workflows/build.yml` – builds, self-test, release. `versions.yml` + `tools/make_versions.py` – writes
  `versions.json` to the branch `versions` every 15 min (avoids GitHub's 60-requests/hour limit).
- `installer/` – DMG background, Windows Inno Setup (`collector.iss`), release notes. Art: `tools/make_installer_art.py`.
- Icon: `resources/Collector_icon.svg` (+ `Collector_icon_1024.png` rendered from it).

## Build and check (Linux, nothing here is shipped)
```
cmake -S . -B /tmp/cb -G Ninja -DCMAKE_BUILD_TYPE=Release -DJUCE_DIR=<JUCE 9 checkout> -DQ_MINIMAL_X11=ON
cmake --build /tmp/cb --target Collector q_snapshot q_script_test
xvfb-run -a /tmp/cb/q_snapshot_artefacts/Release/q_snapshot /tmp/shots   # window PNGs, light/dark, states
/tmp/cb/q_script_test_artefacts/Release/q_script_test /tmp/s && sh -n /tmp/s/install.sh   # Mac install script
```
JUCE: commit d60b7a78030661574a615b586d9325ba7a7fa7dd (same as Ahh!). Real Mac/Windows builds only on GitHub.

## Release
1. Bump `project(Collector VERSION x.y.0)` + `Q_VERSION_SHOWN` in CMakeLists.txt and `VERSION`/`FILEVER` in build.yml.
2. Push to main (after Bernd's OK), wait for the green build.
3. `gh workflow run build.yml -R dmajorsound/Collector --ref main -f release=vX.Y` – check the run uses the right commit.
4. `gh workflow run versions.yml -R dmajorsound/Collector --ref main` so the version list knows the new release.
5. Post the download links.

## Gotchas
- `MainComponent::layout()` alone decides where things are. After a change that moves or shows something call
  `relayout()`, not only `repaint()`.
- JUCE `File::replaceWithText` writes `\r\n` by default – pass `"\n"` for anything a Unix shell or plist reads.
- String literals with non-ASCII must be `utf8("...")` (Util.h); the fonts have no arrows
  or check marks – those are drawn (`Look.cpp`).
- Windows: works on a real PC (Bernd, 2026-12-10), another test to come. The Linux build here is never shipped.
