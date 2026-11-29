# FXC704: the step components in the native sequencer (28 Nov, Opus)

Port of beta build 704's FX commands 90 to 98 (RST RUP RDN MUL SWP GTO SPK PUL HLD) into `native/core/src/seq`, plus build 703's
`rvd` on reversed notes, which the re-pin brought in. FLZ (89) was already ported (build 672: seq.cpp `fxEvs`, flex `clkcores.cpp`).
Branch `n2/fxc-step-components`, based on `sync/beta-704-into-native` (#368: beta 704's page in the repo root).

## What changed
- `song.h` `kFxcCount` 90 to 99; `seq.cpp` enum gets the nine at the end, in index.html's order.
- `Seq::Tr`: `ph / phv / phh / xs / gj` (PUL / HLD / GTO), `tvlv / tpnv / fxvv[16][16]` (SWP's last values, -1 none), `phc` (the first read's
  play decision, not in `fresh()`, as the JS's `T.phc`).
- Counters: `SeqCountChunk` adds `ramp[]` (RUP / RDN plays, reset with `nth` by the same generation: `fresh()` and RST) and `c1gen[]` (CND 1ST's
  own generation `trC1Gen_`, bumped only by RST, copied by `takeOver`). Rows with RUP / RDN get a counter slot as NTH / CND / REP rows do.
- `degStep` next to `scaleSnap` (the JS's `degStep`).
- `seq.h` `SH_RVD` + `SeqEvent::rvd` (build 703: `PLY X1` = a reversed live-engine note's length in lines, 4 when X is 0). **The players do not
  use `rvd` yet** (the live engines' reversed swell is not ported: the field is carried so the sequencer equals the web's).
- The step loop follows the JS line by line: HLD repeats read no row; NTH / CND 1ST do not count repeats; SPK's `cOn` gates fxEvs, FXV, MIDI and
  the no-note mod; SPK 02 drops the STEP_CMDS list and moves `at` to the row's start; PUL / HLD counts (X 1 draws from `rnd()`); GTO and the
  wrapped advance block; MUL's `gap`; RUP / RDN through `nOf`.

## The parity test
- `native/tests/web-ref` re-pinned to beta `d4ce0aa` (build 704) with `node native/tools/web-pin.mjs <dir> <commit>`.
- New edit case `steps` (`tools/seq-golden-web.mjs`, base `vSteps`: tracks 0, 2, 8 (poly) and 4 of ELECTRO, the four not muted on song row 0;
  every new command, with NTH / CHA / CND 1ST / DIR / SCA / RET / RTV / FXS around them; two edits mid-run). Golden
  `native/tests/golden/seq-edit-steps.json`, read by ctest `seq_takeover` (25 of 25 edit goldens equal, takeover at every step) and
  `live_step_dump`.
- `seq-chop-rev.json` re-made: the JS now writes `rvd` on reversed notes; the C++ equals it.
- `node native/tools/seq-golden-web.mjs --live-only | --edit | --chop`: no FAIL against the new pin.
- Mutation check (by hand, sed on seq.cpp, `test_seq_takeover`): 11 mutants of the new code; killed: MUL's gap, RST, the swing slot's `xs`,
  RUP / RDN off (semitones), degStep (scale steps), HLD reading its row again, GTO off, the repeats' cached play decision, SPK 01's `cOn`, SPK 02's
  command drop and its `at`, SWP's point times. Surviving (equivalent on this song): NTH / CND not counting the repeats (the repeats take the cached
  decision; only a later pass of the same row would show the counter), `gj` not reset at the wrap (a step count equal to the row number then).
- `native/tools/census.mjs` FXC list: the nine names added (ctest `census` compares it with index.html).
- `envlines-web.json` re-made (the pinned `songBpm` / `songLpb` text changed; the C++ equals it).
- Test edits: `test_song` (the "past FXC" command is now 99), `test_live_step_dump` (25 edit cases).

## Not done
- `rvd` playback on live engines (build 703's swell + stop): a player change, not the sequencer.
