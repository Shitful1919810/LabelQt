# Contributing to LabelQt

## Code style and ownership

- C++23, Qt 6, UTF-8. Use `PascalCase` classes, `camelCase` functions and `m_` members.
  Format changed C++ with the repository clang-format style; format CMake manually.
- Prefer small classes and explicit Qt ownership. Disconnect internal widget signals before child teardown.
  Clear borrowed pointers before the owner resets; use `QPointer` for QObject references across callbacks.
- Never rebuild a menu from its own action. Update state in place or defer rebuilding until the action returns.

## Boundaries

Keep models and formats in `src/core`, workflows and IO in `src/services`. See [architecture](docs/architecture.md)
for individual owners. Do not introduce WPF, .NET or Windows-only dependencies.

- **Desktop:** `MainWindow` wires Widgets and feedback. Page controls belong to `ProjectViewController`,
  image loading, caching, preload and viewport restoration to `ImagePageViewController`, and selection
  to `LabelSelectionController`. Update markers and tables in place on label edits.
- **Editing:** commit table edits synchronously before navigation/save. Defer only refresh; recheck session,
  page and label identity, preserving newer drafts and selection via `EditorStateController`.
- **Android preview:** follow [mobile contracts](docs/android-development.md) and update the
  [user guide](docs/android-user-guide.md) for behavior changes. Extract shared rules, not hidden Widgets.
  Keep Python desktop-only without removing shared identity, version or commit infrastructure.
- **Preferences:** configure behavior and shortcuts in `AppPreferences`, `preference.json` and the dialog.
  Reuse defaults and JSON shape; keep table pages in focused widgets. Store local layout/resume state
  through `SessionStateStore`, not project metadata or preferences.
- **Text:** use `tr()` or QML `qsTr()`/`qsTranslate()`. Update zh_CN, zh_TW, ja_JP and en_US under
  `translations/`; verify runtime contexts, especially namespaced classes.

## Data safety

- Decode external TXT with `LabelPlusDocument::readFromBytes`. Keep validation symmetric. Use only
  `ProjectMetadataService` for compressed `LabelQtMetadata`; it is not encrypted. Never store secrets there.
- Use `LabelEditController` bound to `ProjectController`; reversible edits include `UndoStack` undo/redo
  using shared apply helpers. Preserve IDs on reorder, rename and undo; allocate new IDs for paste/merge.
- Workers operate on snapshots. Check session/version on return. External edits use
  [ProjectTaskService](docs/automation-foundation.md). Script secrets go through QtKeychain, not JSON, logs or preferences.
- [Rename and recovery](docs/persistence-safety.md): acquire the project write transaction before
  `RenameDirectoryLocks` in canonical sorted order. Hold through commit or rollback.
- [Text diffs](docs/proofreading-diff.md) go through `TextDiffService`, line mode off. Preserve the CJK gate
  and `cmake/DiffMatchPatchCleanup.cpp` Qt 6 adapter (upstream invalidates QList pointers).
  Only `DiffCleanupTests` calls cleanup directly; run ASan/UBSan on dependency upgrades.

## Verification and delivery

- Use [devtools](docs/devtools.md) for quick and full checks. Test changed models with
  `QAbstractItemModelTester` where practical; cover interaction regressions with headless QTest.
  Validate mobile host, desktop, APK and device separately per [mobile checks](docs/android-development.md#验证与交付).
- Keep guides and module routes aligned with behavior. Write Chinese commit messages using
  [.gitmessage.txt](.gitmessage.txt); include actual verification and risks. Enable via `git config commit.template .gitmessage.txt`.
- Review new dependencies and bundled assets, scripts or integrations. Update [README](README.md),
  [dependencies](docs/porting-dependencies.md), local licenses and [notices](THIRD_PARTY_NOTICES.md).
  GPL-only Qt modules require explicit approval. Never commit Qt SDKs, Qt sources, runtime binaries or signing keys.
- Follow the [release checklist](docs/release-checklist.md) for Windows dynamic/static and Linux RPM.
  Windows static requires [license, source and relinking review](docs/windows-static-relinking.md).
  Linux static and DEB remain experimental.
