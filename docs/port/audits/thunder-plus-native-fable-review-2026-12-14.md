# Fable review of the "For Fable" list, 14 Dec 2026

Reviewer: Fable 5.2. Base: `native` at 1c3726b (batch #805; Android beta 1483, `desktop-native-test`).
Branch: `n1/fable-review-1214` (this file, the fixes, and the cleared list in `docs/port/WORKPLAN.md` section 9).

**How to pick this up (another session or agent).** Take the first row below whose state is `pending`, read its
entry in WORKPLAN section 9 (or, once cleared, in git history at 1c3726b) and the audio-thread paths it names, write the
verdict under "Findings", set the row to `reviewed`, commit and push this branch. Fixes go on this branch too (one commit
each, named by finding id). When every row is `reviewed`: remove the rows' entries from WORKPLAN section 9, open one PR
into `native`, merge when every job is green. Permissions (owner): push, branch, open PRs, merge when checks pass,
dispatch `native-android.yml` / `native-desktop.yml` with release=true after the merge.

## State

| # | Item | State | Verdict |
|---|------|-------|---------|
| 1 | n1/note-on | pending | |
| 2 | n1/note-on-bridge | pending | |
| 3 | n1/note-on-chop | pending | |
| 4 | n1/live-swap | pending | |
| 5 | n1/live-fx-swap | pending | |
| 6 | n1/live-pad-masks | pending | |
| 7 | n1/chn-ramp | pending | |
| 8 | n1/chains-readouts | pending | |
| 9 | n1/chains-show | pending | |
| 10 | n1/chains-scope | reviewed 11 Dec (#794) | check entry, then clear |
| 11 | n1/waves-live | pending | |
| 12 | n1/waves-live-edits | pending | |
| 13 | n1/spectrum-tap | pending | |
| 14 | n1/track-analysers | pending | |
| 15 | n1/link-engine | pending | |
| 16 | n1/link-tempo-reapply | pending | |
| 17 | n1/android-devices | pending | |
| 18 | n1/live-pad-note-on | reviewed 11 Dec (#805) | clear |
| 19 | n1/native-render | reviewed 11 Dec (#805) | clear |
| 20 | Older backlog (Auto sizes, pow / sin, Android buffer, 16 Nov queue) | pending | sort: settled / still open |

## Findings

(added as each item is read)
