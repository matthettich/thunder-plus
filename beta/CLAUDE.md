# Thunder Plus: notes for Claude sessions

- Read `HANDOVER.md` first: where things stand, the owner's decisions, and the dated work log (newest first under the To-do).
- **If the owner says "I want to build the helper"** (or asks to start the native I/O helper / multi-channel inputs): follow
  the section "Build the native I/O helper — START HERE" near the top of `HANDOVER.md`, with
  `docs/NATIVE-IO-HELPER-PLAN.md`. It has the owner's answers, the task list (who does what, delegated vs. lead), and when
  each task counts as done.
- **If the owner says "continue the helper"** (or reports how the helper beta went): start at "PICK UP HERE" in the START HERE
  section of `HANDOVER.md` (PR #14, the helper, is merged into `beta` and `main` as of 8 Nov; the `io-helper` branch is history).
- **Native Mac / Windows / Android / iOS apps:** the plan is "Native port" in the To-do section of `HANDOVER.md` with
  `docs/NATIVE-PORT-STRATEGY.md`; the task-by-task plan is `docs/port/WORKPLAN.md` (port work goes on the `native` branch, in
  `native/` only, never in the app's own files). A question about it gets an answer from those, nothing built. Start stage N0 (and only N0)
  only when the owner says so in words, such as "start the native spike".
- Entries dated before 8 Nov 2026 are in `docs/HANDOVER-ARCHIVE.md`.
- **"What do I need to do?" / "what's waiting on me?"** means: read "Owner's to-do" in `HANDOVER.md` (just above the punch list) and summarise it, most useful first. Add an item there whenever work is waiting on the owner.
- **The owner's running test list is "Owner's punch list" in `HANDOVER.md`.** Every build adds its tests there as tickable items
  (which device, what a pass looks like); an item leaves only when the owner reports a result (then it is ticked or becomes a bug
  entry). "Give me my test checklist" means: read that section and make a Claude Doc grouped by phone, computer and hardware.
- **Prompts and plans for another session** (overnight runs, pick-up prompts, delegated work): state the permissions it has, in words: merge PRs when checks pass (and the review rules in HANDOVER), push, create branches, open PRs, dispatch workflows and other git / GitHub actions. Sessions in auto mode block a merge they weren't told they may do, so say it in the prompt (owner, 4 Dec).
- **Fable review is back until the end of December 2026 (owner, 21 Dec 2026; lifts the 15 Dec "no Fable review for now" rule):** audio-thread and native engine work is still built, tested and merged when checks pass, but title such PRs `[NEEDS FABLE REVIEW]` again and list the audio-thread paths in the PR body, as in "Who builds what" below; Fable reviews later in its own chat and fixes as needed. From 1 Jan 2027, unless the owner says otherwise, the 15 Dec rule returns: no `[NEEDS FABLE REVIEW]` marking, still list the audio-thread paths.
- **Who builds what (owner, 10 Dec 2026):** Opus and other models may build anything, audio-thread and native engine work included; they do not stop to ask for Fable. Fable reviews later and fixes as needed: title such PRs `[NEEDS FABLE REVIEW]`, list the audio-thread paths in the body, add them to "For Fable" in `docs/port/WORKPLAN.md` (native) or the HANDOVER entry (beta). They may merge when checks pass. This replaces older rules saying only the lead / Fable writes audio code.
- **Percent complete** for the native port comes from `python3 native/tools/parity-score.py` on `native` (scores `docs/port/PARITY-AUDIT.md`), never estimated by hand; update the audit's rows first.
- Day-to-day work goes on the `beta` branch; `main` only by merging `beta` when the owner asks. Keep `HANDOVER.md` up to
  date at the end of a session.
- The DSP cores the worklets share with the page (`BlipVoice`, `DegradeCore`, `ResonCore`, `PitchFxCore`, `clkSpb`, `FlexCore`, `StepGateCore`, `RetrigCore`, `BBExpr`, `ChaosCore`; `KSString` in …waves) are generated from `index.html` into `chains/` and `waves/`: after changing one, run `node tools/make-fx-cores.mjs` (as `node tools/make-core.mjs` for `makeSeq`).
