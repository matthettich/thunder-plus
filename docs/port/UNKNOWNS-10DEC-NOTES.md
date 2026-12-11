# PARITY-AUDIT UNKNOWN cells checked, 10 Dec 2026

Method: read the code on `native` (this branch) and beta `index.html` (fetched `origin/beta`), and ran these tests (Release build, GCC, 2 cores):

- `ctest -R '^(seq|seq_live|seq_edit_current)$'`, then `seq_takeover`, `seq_extra`, `live_step_dump`: all passed. The step components are covered by the `steps` case of `native/tests/golden/seq-edit-cases.json` (made by `native/tools/seq-golden-web.mjs` 223 from the pinned beta, played by `test_seq_takeover.cpp` 399). `seq_extra` does not draw RST..HLD (`seq-extra.mjs` 34 builds its pool from FXC0).
- `engine_xeng2` (table / resynth / bytebeat voices against the JS), `pumpsynth_pads` (FREEZE), `fx_swapfade` (pump BOUNCE), `live_chlvl`: all passed.
- `node --test tests/native-rec.test.js`: 11 of 11 passed (REC on the native playhead).

Findings that changed a row beyond its first guess:

- Output routing: `MixSet key 6` is the master OUT level, not a hardware output. The web app has no per-bus hardware output choice either (no `maxChannelCount` in beta), so the row is N/A.
- Open file from the OS and Open recent on Android: the Kotlin shell (`SongFiles.kt`) is built, but the page does not use `file.*` (`N2-NOTES.md` 30 Nov); beta has no `file.ready` / `file.opened` consumer, and `recentAdd` needs a desktop path or a File System Access handle, which a WebView has neither of.
- Drive sign-in on the desktop shells: popups are sent to the system browser and the page gets no window (`main_win.cpp` 283-287, `main_mac.mm` 325-328). The Android WebView has no popup handling (`MainActivity.kt` 67-86); only the Fold can tell.
- Chains screen telemetry: the native feed passes only `peaks` and `peaksIn` (`index.html` 37450); `mods`, `shows`, `jacks`, `byp` and `load` are "not metered, by ruling" (`CORE-BRIDGE.md` 217). New row in section 10.
- Scope / spectrum screens read the page master with `createAnalyser`; blank in a native run (G7 in `N2-PAGE-CLIENT.md`).
- `wavesl`: `XKind::Other`, so SongFit refuses the song with the `engine` reason (no silent twin).
- The page's recent list keeps 8 entries (`recentAdd` slice), not 64; 64 is the desktop shell's path grant.

Owner tests left: hand-played pad latency (Fold, Mac, Windows) and Drive sign-in on the Fold; one click on a desktop build confirms the Drive toast.
