# N4: desktop release packaging (rolling Mac / Windows test builds)

Branch `n4/desktop-release`, PR into `native`. Only `.github/workflows/native-desktop.yml` and this file changed. No shell source was touched.

## What was added (`.github/workflows/native-desktop.yml`)
1. **Job `desktop-test-link` ("Rolling desktop test builds")**. Runs after both shell jobs (`windows`, `macos`) succeed, for pull requests from this repository, manual runs and pushes to `native` (the same `if` as the Android link job). It publishes ONE rolling pre-release with the fixed tag `desktop-native-test`, updated in place (`gh release upload --clobber`), holding `thunder-plus-native-test-mac-arm64.zip` and `thunder-plus-native-test-win-x64.zip`. The release notes give branch, PR number, head sha, run URL, build time (UTC), checksums, "unsigned" with the open instructions, and "NOT the Electron desktop app". Own concurrency group (`desktop-native-test-link`, no cancelling), `contents: write` on that job only.
2. **Job `desktop-release-publish`**. Only on a push to `native` whose head commit message contains `[release-desktop]`, or a manual run with `release` ticked (new inputs `release` and `version`); never for a pull request. It creates a PRE-release `native-desktop-<version>` (version = the input, or `0.0.0-native.<run number>`) with assets named in the shells' pattern (see the mismatch below).
3. The two shell jobs, their steps, artifact names and 14-day retention are unchanged.

## Fixed URLs
- Mac (Apple Silicon): https://github.com/matthettich/thunder-plus/releases/download/desktop-native-test/thunder-plus-native-test-mac-arm64.zip
- Windows x64: https://github.com/matthettich/thunder-plus/releases/download/desktop-native-test/thunder-plus-native-test-win-x64.zip
- Page with both and the notes: https://github.com/matthettich/thunder-plus/releases/tag/desktop-native-test

Tag safety: `desktop-native-test` is not `v<digit>` (the Electron updater and the shells' own check follow only that form, and `/releases/latest` never returns a pre-release) and does not match the Android check `^native-android-(stable|beta|test)-<N>$`. Release tags of the release job are `native-desktop-<version>`: same reasoning. Never rename either onto a `v<digit>` form.

## How to install (owner)
Mac (Apple Silicon only):
1. Click the Mac link above. A zip downloads.
2. Double-click the zip. It gives you Thunder Plus.
3. Drag Thunder Plus into Applications.
4. Right-click Thunder Plus, choose Open, then Open again in the box. Only the first time. (Or in Terminal: `xattr -dr com.apple.quarantine "/Applications/Thunder Plus.app"`.)

Windows:
1. Click the Windows link above. A zip downloads.
2. Right-click the zip, Extract All. Keep the whole folder together.
3. Open the folder and double-click Thunder Plus.exe.
4. If Windows SmartScreen says it protected your PC, click More info, then Run anyway.
5. Optional, for double-clicking .thunder files: in a Command Prompt in that folder run `"Thunder Plus.exe" --register-file-type`.

To update: click the link again and replace the old folder / app. It is a different program from the Electron app and does not touch it.

## Updater naming (Mac name decided; tag rules still open)
The shells' check (`native/desktop/shared/update_check.{h,cpp}`, H8 section "Open questions" 1) offers a release only if ALL of these hold:
- it is not a draft and NOT a pre-release;
- the tag is exactly `v<digits>(.<digits>)*`;
- it carries `Thunder-Plus-native-<tag without v>-win-x64.zip` (Windows) or `Thunder-Plus-native-<tag without v>-mac-arm64.zip` (Mac);
- its version is newer than the app's.

What this workflow does differs on purpose:
- **Mac is arm64 only** (CI builds one architecture). DECIDED (owner, 29 Nov: no Intel Mac): arm64 only. The shells updater now reads `...-mac-arm64.zip` (`kNativeAssetSuffix` in `update_check.h`), so the asset name matches.
- **Pre-release and non-`v` tag**, so the Electron updater (which follows `v<digit>` tags) and the shells can never pick it up by accident. A real offer to users needs a non-pre-release `v<digit>` tag, which the Electron updater also sees.

So today the shells' "Check for update" offers nothing from these releases. Decisions:
1. Mac asset name: DECIDED. arm64 only; owner, 29 Nov: no Intel Mac. `kNativeAssetSuffix` is `mac-arm64.zip` (tests updated). No universal build is needed.
2. When a real native release exists: tag `v<digits>` and not a pre-release, and settle how the Electron updater must treat that tag (it reads the same tag form; check `electron/updater.js` first). The `desktop-release-publish` job would then need `--prerelease` removed and the tag changed; I left it safe.
3. Windows asset name already matches (`win-x64`), only the tag / pre-release rules differ.

## Untested
- The workflow cannot run locally: the two new jobs were only YAML-validated and read through (see the PR for what CI showed). The `desktop-release-publish` job is not run by a pull request, so it has never run.
- Nothing from the zips was run on real Macs or Windows PCs. The Mac zip is ad hoc signed, not Developer ID signed or notarised; the Windows exe is not Authenticode signed.
- That the zip made by `ditto` keeps its symlinks and permissions after the double zip of artifact upload and download.
- The shells' update check against a real release.

## Windows hardware punch list (ready to paste)
Pump (MASTER, pump effects) is in the Windows build since #397 (merged 30 Nov, W-PUMP): the pump effects and synths should play, so a missing pump is a fail.

- [ ] **Windows PC: first launch.** Download the Windows zip from the fixed link, extract all, run Thunder Plus.exe. Pass: SmartScreen shows "More info" then "Run anyway" (expected, unsigned), then the app window opens with the Thunder Plus page and no error box.
- [ ] **Windows PC: a song plays through WASAPI on the default output.** Open a song and press play. Pass: sound comes from the default Windows output, no crackle, the meters move.
- [ ] **Windows PC: switch the output device in Settings > Audio.** Pick another output (headphones, USB interface) while stopped, then play. Pass: sound comes from the chosen device, and after restarting the app the choice is still there.
- [ ] **Windows PC: a MIDI controller plays notes (WinMM) and a loopback shows steady clock.** Plug in a controller and play a synth or pad. Then loop a MIDI output to an input (loopMIDI or a cable) with clock sent. Pass: notes sound with no stuck notes, and the incoming clock tempo stays steady (no jumping) for a minute.
- [ ] **Windows PC: double-clicking a .thunder file opens it in the running app.** Run `"Thunder Plus.exe" --register-file-type` once, keep the app open, double-click a .thunder file in Explorer. Pass: no second window appears, the open app comes to the front and loads that song.
- [ ] **Windows PC: Check for update answers.** Use the app's Check for updates menu item. Pass: a message box answers ("You have the newest" or "Couldn't check" if offline); it does not hang or crash. (It offers nothing from the test pre-releases, see above.)
- [ ] **Windows PC: 10 minutes of playback with the window minimised.** Play a busy song and minimise the window. Pass: after 10 minutes, no dropouts or clicks heard, and the window restores normally.
