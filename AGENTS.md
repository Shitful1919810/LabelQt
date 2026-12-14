# LabelQt agent guide

C++23 / Qt 6 LabelPlus editor. Use UTF-8; keep edits localized. No WPF/.NET or Windows-only dependencies.

## Read on demand

- Start unfamiliar work with `python scripts/devtool.py module-map <topic>` (omit topic for index).
  Follow [contribution rules](CONTRIBUTING.md) and the relevant [architecture](docs/architecture.md) section.
  Find headings with `rg -n '^## ' <file>`; do not load every linked document.
- Android: [engineering contracts](docs/android-development.md); check [behavior](docs/android-user-guide.md)
  for UX changes and [build](docs/android-build.md) for tooling. Technical preview, not a release target.
- Save, rename, recovery: [persistence safety](docs/persistence-safety.md). Automation: [task contract](docs/automation-foundation.md).
- Keep current behavior in guides, open work in [TODO](TODO.md). Do not duplicate plans, completed checklists or session logs here.

## Invariants

- Share models/format in `src/core` and workflows in `src/services`. Widgets (`src/ui`) and Quick (`src/mobile`)
  are separate adapters. Keep business logic out of MainWindow, QML and JNI.
- Decode via `LabelPlusDocument::readFromBytes`; keep read/write validation symmetric. Internal TXT metadata
  only via `ProjectMetadataService` / compressed `LabelQtMetadata`. Never discard recovery evidence.
- Edit labels via `LabelEditController`; include undo/redo via `UndoStack`. Workers use snapshots;
  validate session and dependencies on the owner thread before applying. Script secrets only via QtKeychain.
- UI text: `tr()` / `qsTr()` / `qsTranslate()`, update all four `translations/labelqt_*.ts` and run
  `python scripts/check_translations.py`. Settings and shortcuts: `AppPreferences`, `preference.json`, preference UI.
- Review dependencies and licenses; GPL-only Qt modules require explicit approval. Never clang-format CMake files.

## Verify and hand off

- Docs / quick: `python scripts/devtool.py check --mode fast`. Full desktop: `python scripts/devtool.py check --mode all --preset linux-debug`.
  See [devtools](docs/devtools.md) for focused checks and ccache.
- Android: distinguish host tests, APK build and device checks. Run the optimized APK command alone from repo root
  (no env prefix or chaining): `python scripts/devtool.py build-android --preset arm64-relwithdebinfo`.
- Commit messages in Chinese per [.gitmessage.txt](.gitmessage.txt); include actual checks and risks, omit empty sections.
