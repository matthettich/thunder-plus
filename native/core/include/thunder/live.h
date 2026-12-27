/* Thunder core: the LIVE host, public C API (unit U37: P0 wrote this contract, P5 implemented it in core/src/live/live_api.cpp over thunder::LiveHost; what the live host does not build yet is said under THUNDER_LIVE_CAP_*).
   The real-time counterpart of render.h: a song, the pads the host has rendered, and a transport, played in real time through the sequencer, the voices,
   the mixer, the effects and the master chain, and pulled by the host's audio callback. A C API, so that wasm, Kotlin / JNI and Swift bind to it the
   same way. No callbacks (one exception: the release of thunder_live_pad_layers_take), no C++ types, no exceptions cross it; every argument is checked and a bad one is a return code, never a crash.
   Wraps thunder::LiveHost (core/src/live/live_host.h). The design, the rulings and the reasons are in docs/port/U37-DESIGN-DRAFT.md (sections 3, 4, 5, 12)
   and docs/port/U37-P0-NOTES.md; where this header and the draft differ, this header (once frozen) wins.

   TWO HOST MODELS
     A threaded SHELL (Android / Mac / Windows): a CONTROL thread (the UI side: every call marked CONTROL, one at a time) and an AUDIO thread (the device callback:
       thunder_live_process only). Both run at once. Any other thread may call the ANY functions.
     The WEB: one thread. The AudioWorklet's message handlers run on the rendering thread BETWEEN process() calls; the page cannot share memory with the module.
       Handlers play the CONTROL role and process() the AUDIO role, never at the same time. Everything a CONTROL function does (a parse, a Seq, an effect object, a pad
       copy) therefore steals time from the quantum (2.67 ms at 48 kHz); the host decides when to call them (the lead's ruling D2 / D3: whole song text, debounced).
     The rules below are written for the shell. In the web they hold trivially; "between quanta" is then the whole story.

   THE QUANTUM  The core renders in fixed quanta of THUNDER_LIVE_QUANTUM = 128 frames, whatever the size of the host's call. A quantum is rendered when its first
     sample is needed and handed out from a small buffer, so the samples are the same for every call size (1, 64, 128, 480, 4096) and no latency is added. The grid
     of quanta is anchored at the first thunder_live_process call (engine frame 0; see TIME). In the web the worklet's blocks are quanta when frame0 is a multiple of 128. One quantum
     runs these NINE STEPS in this order (SongRenderer::quantum, render.cpp:93, is the template; the live host differs where marked NEW):
       1. APPLY COMMANDS (NEW). Pop the command ring into the waiting list; apply, in ring order, every command due in this quantum (see TIME), among them play
          (which first adopts the song snapshot it needs), stop, hold, loop, bpm, lead, perf, stop_track, mix_set, fx_commit, fx_param, meters.
       2. ADOPT (NEW). seq_adopt(song slot, runner) (session.h:100); THEN, if step 1 stopped the play or the Seq was dropped (stop, held-and-dropped, ended-and-dropped),
          PadsHost::seqGone() (pads_snap.h): it MUST come before this quantum's beginQuantum, so that a snapshot may be adopted with a null Seq; THEN
          PadsHost::beginQuantum(players, runner.seq()) (pads_snap.h), EVERY quantum, passing the Seq the runner uses (null when there is none): it publishes the board (the epoch of the
          buffer each voice slot is on), adopts a newly published pads snapshot (Players::setPads) and points the Seq's chop table at the current snapshot. Then the bus plan, the PDC plan and
          the master configuration. The pads adopt is ALWAYS after seq_adopt and before the runner, so that a Seq that has just been adopted gets the current chop table before it steps.
          (The host's sessions are made with opts.chop = nullptr: beginQuantum sets the table.)
       3. CLOCKS. players.setTime(t0, frame), mixer.setTime(t0); t0 = frame / sample_rate.
       4. MIDI BEGIN. midi_begin(midi, t0, 128 / sr, latency, audible mask) (midi_host.h:18). Unconditional, also when no step is due. Then, IMMEDIATELY AFTER it returns: the direct MidiSched::stop / start queued by step 1 (see MIDI).
       5. STEP. runner.pump(t0, lead, ...): the catch-up skip, EXACT STOP, at most 3 steps (runner.h:50). For each step: MidiSched::onStep, then every event of
          the step is dispatched (mixer, beat clock, effects, Players): the order of render.cpp:106-108. NEW against the renderer: the runner, hold, the HELD and ENDED
          reports, the optional step dump.
       6. MIDI END. midi_end(midi, t0, seq time, seq tempo, seq alive) (midi_host.h:22). Unconditional.
       7. SONG OVER. Once, when the sequencer has ended: Players::songOver(seq end time: the last step's start plus its line); the host stops MIDI 0.3 s later (see MIDI).
       8. SOUND. players.render into the mixer's inputs, mixer.render (tracks, effects, master chain), the meters.
       9. AFTER THE BLOCK. Post the events (clock, position, meters, state ...), publish the statistics. The host then drains MIDI records and, in a shell that runs
          the core's own MIDI pump, calls thunder_midiout_clock_map (midiport.h:119: AFTER the block).

   TIME         THE API SPEAKS HOST FRAMES; THE ENGINE RUNS ITS OWN GAPLESS COUNT (ruling D11 holds at the boundary). A host frame is an int64 on the HOST's timeline (`currentFrame` in the worklet, the callback's running
                count in a shell): never seconds, never a wall clock. The engine counts the frames IT has rendered from 0, and every time it works with (the sequencer, the voices, the mixer, the timers) is
                engine frame / sample_rate; the host's frame of an engine frame is engine + one offset, set by the first thunder_live_process call (engine frame 0 = its frame0) and CHANGED by a re-anchor. So the
                song's audio is bit-for-bit the same whatever frame0 the host starts at (0, 37, 2^31, 10^12).
                A call's frame0 must equal the previous call's frame0 + its frames; a call that does not is a RE-ANCHOR: nothing inside the engine moves (no step is skipped or repeated, no silence, no burst, the
                output across the seam is the uninterrupted run), the offset changes so that this frame0 names the next sample, it is counted in stats.reanchors and reported as an ERROR record (where REANCHOR,
                value = frame0 - the expected frame, may be negative). A forward gap's frames never happen; a backward jump replays host frame numbers. A suspended context that does not advance currentFrame leaves
                no hole. frame0, t0 and `at` above 2^62 are E_ARG (process: E_ARG, the outputs zeroed).
                A command carries `at`: a HOST frame, or THUNDER_LIVE_NOW (-1). It is converted to engine time at the moment it is judged, with the offset then in force: so a timed command that waits across
                a re-anchor is judged against the new mapping, and a command whose `at` fell in a skipped gap is due at the next quantum and applied there. Without `at` / with an `at` in the past it is applied
                at the top of the next quantum. With a future `at` it waits in a list of 64 and is applied at the top of the quantum that CONTAINS `at` (so up to 127 frames early); the commands that carry a time
                on into the sound (stop, stop_track, mix_set, fx_param) use `at` sample-accurately from there. Commands are applied in the order sent (RING ORDER), whatever their `at`: a due command is never
                held behind a later-sent one. A 65th waiting command is applied at once instead and counted (stats.cmd_late; one ERROR record a quantum at most). A STOP and a PLAY CLEAR the waiting list
                (stats.cmds_cleared counts the commands dropped): a timed bpm / loop / perf / stop / mix_set of the old play never lands in the next. play has no `at`: its `t0` (a host frame) is its time.
                Every EVENT record's `f`, stats.frames and stats.frame_origin are HOST frames (converted with the offset in force when the record is posted). The MIDI records of thunder_live_midi_drain are the one exception: they carry the ENGINE frame (see MIDI).

   ERRORS       int functions return 0 or a negative THUNDER_LIVE_E_*; thunder_live_create returns NULL and writes its err text. A failed call changes nothing, unless
                its own comment says so. E_BUSY (a fixed ring is full) changes nothing and loses nothing: THE CALLER OWNS THE RETRY. It must keep the message and call
                again after the next thunder_live_process call has returned (in the web: after the next block; calling again before it cannot help, because only
                process() empties a ring); a caller that drops an E_BUSY message loses the edit. thunder_live_stats.cmd_busy counts them.
   NULL AND DEAD HANDLES  A NULL handle is E_ARG for every function that returns an int (thunder_live_process writes nothing then: it cannot know the buffers' size), NULL for thunder_live_midi, and a no-op for destroy,
                thunder_live_host_stats and thunder_live_free. A DEAD handle (an exception that was not an allocation failure came out of a CONTROL call, which returned E_INTERNAL) answers E_STATE to every call but the getters
                (abi, caps, stats_get, midi, host_stats, poll, alloc, free) and destroy; process zeroes its outputs (when they are valid) and returns E_STATE. A dead handle never runs process again: MIDI notes already sounding on an external port are NOT released by the core, so the shell sends its own all-notes-off (thunder_midi_panic / freeing its thunder_midiout) when it sees E_INTERNAL or E_STATE.
                There is no FATAL record: the audio side cannot post for a handle it
                does not run, and the call that killed the handle said E_INTERNAL. (THUNDER_LIVE_WHERE_FATAL is reserved.)
   OUT OF MEMORY  A CONTROL call NEVER aborts on a failed allocation: it returns E_MEMORY (or E_LIMIT when a budget says no first) and changes nothing. The AUDIO
                path allocates nothing, ever (rt_harness runs it under an allocator that aborts). What a host must still respect: this header's limits and the render.h
                MEMORY figures. Known exception, by construction: in a build WITHOUT C++ exceptions (wasm) the control paths that use std::vector / std::string inside the
                parser (Song::load, SeqVars::load, the pads snapshot's RenderPads copy, the SoundFont parse) cannot catch a failed allocation: there the call may abort. The
                host keeps inside opts.max_song_bytes / max_pad_bytes (E_LIMIT is returned BEFORE any such allocation) and treats a trap as fatal and falls back (ruling D14; docs/port/U37-P0-NOTES.md, question 4). P6 (the wasm target) MUST MEASURE the largest
                song and pad set that stays inside these limits on a phone before the limits are trusted. A native build with exceptions catches them and returns E_MEMORY.
   ABI          Structs that cross the API start with a `size` field (sizeof as the caller compiled it; THE CALLER'S STRUCT MUST BE AT LEAST AS LONG AS `size` SAYS: the core reads `size` bytes of it, a garbage size is a read out of bounds): a field the caller's struct does not reach keeps its default (zero, except thunder_live_play_opts.t0, which is THUNDER_LIVE_NOW when the struct is too short to hold it),
                a field a newer caller has and this build does not know must be zero. Zero-fill, set `size`, set what you want; every zero is the default. Event records
                have fixed sizes, the same on wasm32 and 64-bit (no pointer, no size_t, no long): see EVENTS. A function a build does not have is not exported; the
                caps words (thunder_live_caps, thunder_live_caps2) say which optional parts the build has.

   NOT IN THIS API  (the 20 ms CHN switch ramp IS built since n1/chn-ramp: a PLAYING song_publish that turns a track's chain on or off crossfades it, chost.h THE CHN SWITCH RAMP; nothing to call);
                (the chains sidechain taps and sends, C3, ARE built: THUNDER_LIVE_CAP_CHAINS_SC; the pump service() driver, C4, IS built:
                thunder_live_collect makes a live chain's pump spares, ChainsHost::serviceSpares; Resample takes, C4, ARE built: thunder_live_resample_poll, section 6c); the U04 drum module (U04's
                seam is not wired (Ableton Link follow IS built since n1/link-engine: section 13, THUNDER_LIVE_CAP_LINK_FOLLOW); live transpose is NOT the drum module's: it is thunder_live_lxp, THUNDER_LIVE_CAP_LXP); a live swap of pump effects IS built (n1/live-fx-swap: fx_plan + fx_commit, section 6, with the 5 ms swap fade; no new call, no cap bit; the old "D1" was written before FX1); note.on / note.off
                from the host ARE built since n1/note-on (thunder_live_note_on / note_off, THUNDER_LIVE_CAP_NOTE_ON; previews, the pad flash of a hand-played note and MIDI thru stay with the page: D16); MIDI in (the shells', to the page), Link, recording, input metering; pad renders, song renders and
                stems (render.h); the live engines other than bass / vox / acid / mach (D8: a pad of another kind stays on the SAMPLER route and plays its rendered twin);
                a live master-chain swap while it does not exist in C++ (THUNDER_LIVE_CAP_MASTER_SWAP, below). MIDI clock IN follow IS built: section 10, THUNDER_LIVE_CAP_CLOCK_FOLLOW.
                THIS HEADER IS USED BY THE WEB HOST AND BY EVERY SHELL: nothing in it may assume a page (no DOM, no JSON message names, no wall clock, no Web MIDI).
   THREAD LEGEND    CONTROL: one thread at a time (any thread, never two at once; the same thread that makes the thunder_midi_* / thunder_midiout_* control calls on this
                    host's MIDI handle). AUDIO: thunder_live_process only. ANY: any thread, any time. */
#ifndef THUNDER_LIVE_H
#define THUNDER_LIVE_H

#include <stddef.h>
#include <stdint.h>

#include "thunder/midi.h"      /* thunder_midi, thunder_midi_msg */
#include "thunder/render.h"    /* THUNDER_RENDER_* limits and ROUTE / LIVE kinds, thunder_render_sf_params, thunder_render_live_params (reused, not repeated) */

#ifdef __cplusplus
extern "C" {
#endif

#define THUNDER_LIVE_ABI 1u

#define THUNDER_LIVE_OK 0
#define THUNDER_LIVE_E_ARG THUNDER_RENDER_E_ARG              /* -1  a null, negative, NaN, out-of-range or overlapping argument, or an unknown pad / track / font */
#define THUNDER_LIVE_E_STATE THUNDER_RENDER_E_STATE          /* -2  not allowed now (see each call: no song published, an effects plan still staged, a live-pad change while playing in a build without THUNDER_LIVE_CAP_LIVE_SWAP, a dead handle) */
#define THUNDER_LIVE_E_SONG THUNDER_RENDER_E_SONG            /* -3  the bytes are not a song (or not a vars object) the core can read; the err text says where */
#define THUNDER_LIVE_E_LIMIT THUNDER_RENDER_E_LIMIT          /* -4  a size beyond a limit or the budget (opts.max_pad_bytes, max_song_bytes, the fixed counts below) */
#define THUNDER_LIVE_E_MEMORY THUNDER_RENDER_E_MEMORY        /* -5  an allocation failed (never an abort from a control call; see OUT OF MEMORY) */
#define THUNDER_LIVE_E_INTERNAL THUNDER_RENDER_E_INTERNAL    /* -6  an unexpected failure inside: the handle is DEAD (only destroy, the getters and thunder_live_alloc / free still work) */
#define THUNDER_LIVE_E_FONT THUNDER_RENDER_E_FONT            /* -7  font_add: not a SoundFont the core can read */
#define THUNDER_LIVE_E_BUSY (-8)                             /* a fixed ring is full: nothing changed; retry after the next process call (see ERRORS) */
#define THUNDER_LIVE_E_UNSUPPORTED (-9)                      /* this build lacks the part (no effects library, a master swap not built): see thunder_live_caps */

#define THUNDER_LIVE_QUANTUM 128          /* frames: the quantum (kRenderQuantum) */
#define THUNDER_LIVE_NOW ((int64_t)-1)    /* `at` / t0: as soon as possible */
#define THUNDER_LIVE_PADS THUNDER_RENDER_PADS            /* 256 */
#define THUNDER_LIVE_TRACKS 32            /* tracks 0 .. 31; the master column / master effects / master strip is index 32 (kSongNT) in the calls that say so */
#define THUNDER_LIVE_MASTER 32
#define THUNDER_LIVE_MAX_FONTS 64   /* fonts a live host holds: the General MIDI font and one per preset of the owner's own fonts (N5; the offline renderer keeps its 16) */
#define THUNDER_LIVE_MAX_SONG_BYTES THUNDER_RENDER_MAX_SONG_BYTES   /* the ceiling of opts.max_song_bytes (16 MiB) */
#define THUNDER_LIVE_MAX_VARS_BYTES THUNDER_RENDER_MAX_VARS_BYTES   /* 4 MiB */
#define THUNDER_LIVE_MAX_PAD_FRAMES THUNDER_RENDER_MAX_PAD_FRAMES   /* one pad (or variation) at most 2^28 frames */
#define THUNDER_LIVE_DEFAULT_PAD_BYTES ((uint64_t)256 << 20)        /* opts.max_pad_bytes == 0: the computer's budget of ruling D7 (a phone host passes 128 MiB) */
#define THUNDER_LIVE_CMD_RING 256         /* commands the control side can have queued (a fixed ring; the 257th is E_BUSY) */
#define THUNDER_LIVE_CMD_WAIT 64          /* timed commands waiting for their frame */
#define THUNDER_LIVE_FXPARAM_RING 64      /* fx_param messages queued */
#define THUNDER_LIVE_SONG_RING 16         /* song snapshots published and not yet adopted (SnapSlot<SongSnap>::N); the 17th publish is E_BUSY */
#define THUNDER_LIVE_PADS_RING 16         /* pads snapshots published and not yet adopted */

/* create flags */
#define THUNDER_LIVE_F_MIDI 1u            /* the host makes and OWNS a thunder_midi (see MIDI); without it every MIDI function below is E_STATE / NULL and the song's MIDI instruments are not parsed */
#define THUNDER_LIVE_F_EFFECTS 2u         /* the host makes the track and master effects hosts (FxBank). Without it the song's effects are not played and fx_plan / fx_commit / fx_param are E_STATE */
#define THUNDER_LIVE_F_MASTER 4u          /* the host makes the master chain (mastering + safety limiter) and the master effects hook */
#define THUNDER_LIVE_F_METERS 8u          /* the host makes a MeterBank (meters events only while thunder_live_meters_want has switched them on) */
#define THUNDER_LIVE_F_DUMP_STEPS 16u     /* TEST ONLY: thunder_live_dump_step is available (see there); costs a ring of opts.dump_steps steps and a copy of every step's events on the audio thread */
#define THUNDER_LIVE_F_PAGE_TIMING 32u    /* TEST ONLY: voices timed as the web page's player (VoicePool::setPageTiming, "never on in an app"), for the A/B against the JS engine */
#define THUNDER_LIVE_F_CHAINS 64u         /* the host makes a chains host (ChainsHost, live; opts.chains_bytes is its memory budget): the song's chains play (see CHAINS below). create fails ("out of memory") when it cannot be made. Without it the host is as it was: no chain, no bus, thunder_live_chain_edit is E_STATE */

/* caps (thunder_live_caps)
   BITS IN USE (all 32: the word is FULL, new caps go in caps2): 0 EFFECTS, 1 MASTER_SWAP, 2 LIVE_SWAP, 3 SF, 4 TAKE, 5-8 ENGINES, 9 CHAINS, 10 METERS2, 11 FXVALUES, 12 NOTES, 13 METRO, 14 FXHOLD, 15 COUNT_IN,
   16 FXSTATE, 17 PSYN, 18 PADSET, 19 LXP, 20 LOWLAT, 21 CHAINS_SC, 22 FX_SC, 23 RESAMPLE, 24 STRETCH, 25 NOTE_ON, 26 CLOCK_FOLLOW, 27 SCOPE, 28 WAVESL, 29 CHAINS_TEL, 30 WAVES_EDIT, 31 LINK_FOLLOW. */
#define THUNDER_LIVE_CAP_EFFECTS 1u       /* tfx effects can be made (the effects library is linked); fx_plan does not answer E_UNSUPPORTED. Set by P5 when the core is built with THUNDER_HAVE_TFX */
#define THUNDER_LIVE_CAP_MASTER_SWAP 2u   /* thunder_live_master_config works while a song plays (built in C++ by U37 P3, set by P5 in every build) */
#define THUNDER_LIVE_CAP_LIVE_SWAP 4u     /* thunder_live_pad_live may be called while a song plays (a parameter-only change is applied at the top of the next quantum; a rebuild is swapped in by the audio thread at a quantum boundary, new notes play the new pool, notes already sounding ring out on the old one). Set by n1/live-swap */
#define THUNDER_LIVE_CAP_SF 8u            /* font_add / pad_sf work (n1/live-soundfont: set in every build; the SoundFont pool's voices are the offline renderer's, so an sf pad sounds the same bits as thunder_render_set_pad_sf). A build without it answers E_UNSUPPORTED */
#define THUNDER_LIVE_CAP_TAKE 16u         /* thunder_live_pad_take is available (PadsHost::setPadTake, built in P2; set by P5 in every build) */
#define THUNDER_LIVE_CAP_CHAINS 0x200u    /* F_CHAINS exists and thunder_live_chain_edit works (bit 9: set by P5 / C2 in every build; bits 5..8 are CAP_ENGINES) */
#define THUNDER_LIVE_CAP_ENGINES 0x1E0u   /* bits 5..8: live engines built: bass 1<<5, vox 1<<6, acid 1<<7, mach 1<<8 (THUNDER_RENDER_LIVE_x kind k: bit 4 + k). all four set (n1/live-engines-host): a pad given pad_live plays its engine whatever its route; its buffer stays the sound when it has no node */
/* M1 */ #define THUNDER_LIVE_CAP_METERS2 0x400u   /* bit 10: thunder_live_meters_set, thunder_fx_type_name and the FXLVL / FXDYN records exist (METERS-DESIGN 5a; set in every build; needs F_METERS to be used) */

typedef struct thunder_live thunder_live;

/* ---- 1. LIFE ---------------------------------------------------------------------------------------------------------------------------------------------- */

/* Create options. `size` first. Every zero is its default. opts == NULL: all defaults. */
typedef struct thunder_live_opts {
  uint32_t size;
  uint32_t reserved0;           /* must be 0 */
  double sample_rate;           /* Hz, 8000 .. 384000; 0: 48000. The host's rate: ctx.sampleRate / the device's. NaN or outside: E_ARG */
  uint64_t max_pad_bytes;       /* THE MEMORY BUDGET (ruling D7): pads + variations + fonts (copy and tables) + decoded SoundFont PCM + live-engine nodes, in bytes, INCLUDING buffers retired
                                   but not yet freed (voices still read them). 0: THUNDER_LIVE_DEFAULT_PAD_BYTES. Above 2^31: E_ARG. A call that would pass it returns E_LIMIT and changes nothing */
  uint64_t max_song_bytes;      /* the longest song text song_publish takes; 0: 16 MiB; above 16 MiB: E_ARG. A parse tree is 8.6 to 15.5 times the text (render.h MEMORY): a web host passes less */
  int32_t max_block;            /* the most frames one process call will pass, 1 .. 1048576; 0: 128. A process call above it is E_ARG. The quantum is 128 whatever this says */
  uint32_t flags;               /* THUNDER_LIVE_F_* */
  int32_t max_voices;           /* sampler voices (the SoundFont pool has its own 32); 0: 64; 1 .. 256 */
  int32_t dump_steps;           /* F_DUMP_STEPS: steps the dump ring holds; 0: 256 */
  uint32_t reserved1, reserved2;/* must be 0 */
  uint64_t chains_bytes;        /* APPENDED by C2 (the `size` rule: an older caller's struct ends before it and gets 0): F_CHAINS: the chains host's TOTAL memory budget in bytes (the patches of every node, the swap's second set included: chost.h MEMORY).
                                   0: 1.5 GiB (kChainsHostDefaultBudget); a phone host passes less. A plan that would pass it is refused whole (the song plays with the chains it had, counted: stats.chains_over_budget). Ignored without F_CHAINS */
} thunder_live_opts;

/* ANY. The ABI number this header is (THUNDER_LIVE_ABI) and the optional parts this BUILD has (THUNDER_LIVE_CAP_*): the page's hello / caps. They do not depend on a handle. */
uint32_t thunder_live_abi(void);
uint32_t thunder_live_caps(void);

/* ---- CAPS2: the SECOND caps word (n1/caps2). THE FIRST WORD IS FULL (bit 31 is THUNDER_LIVE_CAP_LINK_FOLLOW): THE NEXT CAPS GO IN CAPS2. ----------------------------------------------------------------
   ANY, no handle, like thunder_live_caps: the optional parts this BUILD has, THUNDER_LIVE_CAP2_* bits. A bit is set where the part is built, as in the first word.
   OLD CORE   THUNDER_LIVE_CAPS2 (a macro) says this header declares thunder_live_caps2. A shell built against a header without it treats caps2 as 0 (`#ifdef THUNDER_LIVE_CAPS2`, the way it guards
              THUNDER_LIVE_F_CHAINS / THUNDER_LIVE_CAP_LOWLAT); a JNI side without the native call (UnsatisfiedLinkError) treats it as 0 too. caps2 == 0 means "none of the caps2 parts", never an error.
   HELLO      Both bridges (Android LiveBridge.hello, desktop BridgeSession::hello) send the raw word as `caps.liveCaps2` (unsigned, beside `caps.liveCaps`) and EACH caps2 bit as its own named boolean in
              `caps` (as `noteOn`, `linkFollow` from the first word), so the page never decodes a number: a new bit = a define here + one `.put("name", ...)` / `",\"name\":"` in each bridge + a row
              in docs/port/CORE-BRIDGE.md (section "caps2").
   BITS       bit 0  THUNDER_LIVE_CAP2_NOTE_CHOP (n1/note-on-chop, was RESERVED0): thunder_live_note_on_x exists (hello `caps.noteChop`; section "HAND-PLAYED NOTES"). Set in every build.
              bit 1  THUNDER_LIVE_CAP2_LIVE_PAD (n1/live-pad-note-on): thunder_live_live_ready exists, so a host can send note_on for a LIVE-ENGINE pad where its engine will sound (hello `caps.livePad`; the shells'
                     `live.ready` event; section "HAND-PLAYED NOTES", "LIVE-ENGINE PADS BY HAND"). Set in every build.
              bit 3  THUNDER_LIVE_CAP2_RENDER_SEED (n1/render-seed): thunder_render_opts.has_seed / seed exist; the shells' render.start takes `seed` (hello `caps.renderSeed`). Set in every build.
              bit 2  THUNDER_LIVE_CAP2_RENDER (n1/native-render): thunder_live_render_snap_* exist (hello `caps.nativeRender`; section "OFFLINE RENDER FROM THE LIVE HOST"). Set in every build.
              bit 4  THUNDER_LIVE_CAP2_LAYERS: thunder_live_pad_layers_set / _take and thunder_live_pad_layer exist (section "LAYERED PADS"). Set in every build. The bridges send no name for it: Thunder Plus
                     never makes a layered pad.
              bit 5  THUNDER_LIVE_CAP2_STEM: the track effect STEM (type 'stem', 104) is in the effect host (hello `caps.stem`; without it the page keeps a song with any STEM on its own engine).
                     Set in every build.
              bit 6  THUNDER_LIVE_CAP2_DRY (N1): thunder_live_note_on_dry / thunder_live_note_off_dry exist, and the DRYLVL record (hello `caps.noteDry`; section "DRY NOTES"). Set in every build.
              bit 7  THUNDER_LIVE_CAP2_DRY_LIVE (N3): thunder_live_dry_pad_live / _clear / thunder_live_dry_pads and THUNDER_LIVE_DRY_POLY exist (hello `caps.dryLive`; "DRY NOTES", LIVE ENGINES). Set in every build.
              bit 8  THUNDER_LIVE_CAP2_PLAYER (N4): thunder_live_player_open / _data / _close / _play / _stop exist, and the PLAYER record (hello `caps.player`; section "BUFFER PLAYER"). Set in every build.
              bit 9  THUNDER_LIVE_CAP2_FONT_MAKE (N5): thunder_live_font_make / _take / _free exist, so a shell can hand in the owner's own fonts (hello `caps.fonts`; section "SOUNDFONTS"). Set in every build.
              bit 10 THUNDER_LIVE_CAP2_DRY_SF (N5): THUNDER_LIVE_DRY_FONT exists (hello `caps.dryFont`; "DRY NOTES", SOUNDFONTS). Set in every build.
              bits 11 .. 31: free. */
#define THUNDER_LIVE_CAPS2 1
#define THUNDER_LIVE_CAP2_NOTE_CHOP 1u    /* bit 0 (n1/note-on-chop): thunder_live_note_on_x, a hand-played note with a slice / sync / start offset / gate (set in every build) */
#define THUNDER_LIVE_CAP2_LIVE_PAD 2u     /* bit 1 (n1/live-pad-note-on): thunder_live_live_ready, which live-engine pads a hand-played note plays on which tracks now (set in every build) */
#define THUNDER_LIVE_CAP2_RENDER_SEED 8u   /* bit 3 (n1/render-seed): render.start takes a `seed` (thunder_render_opts.has_seed / seed): a seeded export is repeatable and agrees with the page's (hello `caps.renderSeed`; set in every build) */
#define THUNDER_LIVE_CAP2_RENDER 4u       /* bit 2 (n1/native-render): thunder_live_render_snap_make / _render / _opts / _bytes / _free: the export renders on the core (set in every build) */
#define THUNDER_LIVE_CAP2_LAYERS 16u      /* bit 4: layered pads (set in every build) */
#define THUNDER_LIVE_CAP2_STEM 32u        /* bit 5: the STEM track effect (set in every build; hello `caps.stem`) */
#define THUNDER_LIVE_CAP2_DRY 64u         /* bit 6 (N1): hand-played notes with no track (set in every build; hello `caps.noteDry`) */
#define THUNDER_LIVE_CAP2_DRY_LIVE 128u   /* bit 7 (N3): live engines play dry notes (set in every build; hello `caps.dryLive`) */
#define THUNDER_LIVE_CAP2_FONT_MAKE 512u  /* bit 9 (N5): thunder_live_font_make / _take / _free, a font made ready off the control thread (set in every build; hello `caps.fonts`) */
#define THUNDER_LIVE_CAP2_DRY_SF 1024u    /* bit 10 (N5): SoundFont pads play their font on the dry path, THUNDER_LIVE_DRY_FONT (set in every build; hello `caps.dryFont`) */
#define THUNDER_LIVE_CAP2_PLAYER 256u     /* bit 8 (N4): the buffer player on the dry bus (set in every build; hello `caps.player`) */
uint32_t thunder_live_caps2(void);

/* CONTROL (any thread, once, before anything else). Allocates everything the host will ever need EXCEPT what the calls below add (a song, pads, effect objects): the
   voices, the mixer's delay rings (ELECTRO: about 53 MB at 48 kHz without effects, 94 MB with; 143 / 218 MB at 192 kHz: render.h MEMORY), the event buffers (5.6 MB), the rings,
   the MIDI scheduler when F_MIDI. Returns NULL and writes `err` (NUL-terminated, truncated to err_cap; err may be NULL with err_cap 0) on a bad option or no memory ("out of memory"),
   leaving nothing allocated. The first thunder_live_process call on a thread prepares that thread's Plaits / Elements workspace (pe_prepare(): per thread,
   it allocates) and is the one call that may allocate; stats.thread_prepares counts how many times it happened (more than 1: the audio thread changed). The web does it from its first message handler with frames = 0
   (that handler runs on the rendering thread); a shell cannot run anything on the audio thread before the stream starts (the system makes that thread), so it accepts the allocation in its first callback, before any song plays. The state is
   IDLE: no song, no pads, nothing playing, silent. The handle lives until thunder_live_destroy. */
thunder_live* thunder_live_create(const thunder_live_opts* opts, char* err, size_t err_cap);

/* CONTROL, after the audio thread has stopped calling thunder_live_process and no other call is in flight, and (when F_MIDI) after thunder_midiout_free on the handle's MIDI handle.
   Frees everything, whatever the voices say. NULL is fine. Destroy runs NO quantum and books NO MIDI record (nothing could deliver it: the handle is freed with the host), so a shell that must not leave a hung
   note calls thunder_live_stop, calls process once more, drains / pumps the MIDI records and only then destroys (the duty of docs/port/PICKUP.md: "one more quantum before the host is destroyed"). */
void thunder_live_destroy(thunder_live* L);

/* AUDIO. Writes `frames` samples to out_l and out_r (frames 0 .. max_block; each array needs room for `frames` floats; they must not overlap). The frame of the first sample on the
   host's timeline is `frame0` (>= 0; see TIME). `wall_ns`: the host's monotonic clock at the start of this call in nanoseconds (0: not known: the web has no clock in the worklet, and
   a wasm build may import none); it is only copied into the clock event. No allocation, no lock, no I/O, no exception, bounded work: at most 3 steps per quantum, a fixed voice and
   event count. Takes effect: everything queued by the CONTROL calls above is applied in the quanta this call renders (see THE QUANTUM). The outputs are ALWAYS written (zeros
   on an error). Returns 0, E_ARG (a null handle or output, frames outside 0 .. max_block, frame0 < 0, overlapping buffers; with a NULL handle nothing is written) or E_STATE (a dead handle: silence).
   A re-anchor is not an error (see TIME). Stack use: the deepest path puts about 12 KB (an effects commit) + 7 KB (an LFO step) on the stack. */
int thunder_live_process(thunder_live* L, float* out_l, float* out_r, int frames, int64_t frame0, int64_t wall_ns);

/* ANY. A snapshot of the counters (all since create unless it says otherwise). The audio side's numbers are published once a quantum with relaxed stores: each is a
   valid value, the set is not one instant. `size` first (in: sizeof as the caller compiled it; a field past it is not written). */
#define THUNDER_LIVE_STATE_IDLE 0        /* no sequencer exists and the MIDI scheduler is stopped; voices already sounding may still ring out. Also the state before the first play */
#define THUNDER_LIVE_STATE_PLAYING 1     /* a sequencer is stepping */
#define THUNDER_LIVE_STATE_ENDED 2       /* the sequencer ran out (ENDED record); the MIDI stop follows 0.3 s later and then the state is IDLE */
#define THUNDER_LIVE_STATE_HELD 3        /* EXACT STOP: the sequencer stopped at a pattern edge (HELD record); voices ring out and MIDI keeps running until thunder_live_stop */
/* THE STATE MACHINE. Each cell: state after the event is APPLIED (at a quantum top; the CONTROL call only queues it), then the record posted. STOPPED is a record, not a state: it announces the move to IDLE.
   Hold only arms a flag of the runner (SeqRunner::hold); a held edge, the song's end and the 0.3 s timer are events of the audio side.
     event \ state                 IDLE                   PLAYING                  HELD                     ENDED
     play                          PLAYING, PLAYING       PLAYING, PLAYING         PLAYING, PLAYING         PLAYING, PLAYING   (a new session, Seq and MIDI Start every time; voices are NOT cut; the ENDED timer is cancelled)
     stop                          IDLE, none             IDLE, STOPPED arg 0      IDLE, STOPPED arg 0      IDLE, STOPPED arg 0   (stopAll + MIDI stop; from IDLE the MIDI stop is repeated, harmless)
     hold                          IDLE, none (armed)     PLAYING, none (armed)    HELD, none (no-op)       ENDED, none (armed, no effect)
     a step at an edge, hold armed -                      HELD, HELD (positions)   -                        -
     the sequencer runs out        -                      ENDED, ENDED             -                        -                     (Players::songOver; arms the 0.3 s timer)
     0.3 s after ENDED             -                      -                        -                        IDLE, STOPPED arg 1   (MidiSched::stop; the 0.3 s runs from the SONG's end, max(quantum start, end time), not from the quantum that found the end)
   A play on a host that is PLAYING or HELD does not stop the old song's voices or its MIDI first (the page stops first, as tStop does). */
typedef struct thunder_live_stats {
  uint32_t size;
  int32_t state;                /* THUNDER_LIVE_STATE_*, as of the last quantum */
  int64_t frames;               /* the frame the next quantum starts at (host timeline); 0 before the first call */
  int64_t frame_origin;         /* the frame0 the quantum grid is anchored at (the first call's, or the last re-anchor's) */
  uint64_t quanta, calls;       /* quanta rendered; process calls */
  uint64_t steps, events;       /* sequencer steps played; events dispatched */
  uint64_t seq_dropped;         /* events a step could not hold (Seq::dropped); the tests assert 0 */
  uint64_t runner_skips;        /* catch-up skips of the runner (a held-up audio thread) */
  uint64_t cmds_applied;        /* commands applied (the ring's and the waiting list's) */
  uint64_t pad_bytes_held;      /* what the budget counts: current + in snapshots + retired buffers still waiting for their voices */
  uint64_t pad_bytes_retired;   /* of those, retired: freed by thunder_live_collect once no voice of their pad reads them */
  uint64_t pad_budget;          /* opts.max_pad_bytes as made */
  uint64_t session_bytes;       /* the PLAY's SeqSession registries (roll pages, counters, ids): bytes */
  uint64_t dump_dropped;        /* F_DUMP_STEPS: steps the dump ring refused (a test that sees > 0 is invalid) */
  int32_t latency_frames;       /* the master chain's look-ahead + the PDC delay: what the output is later than the song's time (a render trims it) */
  int32_t voices;               /* voices sounding: sampler + SoundFont + live engines */
  int32_t peak_voices;
  int32_t notes, notes_played, notes_late, notes_no_pad, notes_live, notes_sf, notes_var_missing, notes_stretched, events_ignored;   /* PlayerStats: as RenderStats */
  int32_t pad_buffers;          /* PadBufs alive (current, in snapshots, retired) */
  int32_t pad_retired;          /* of those, retired */
  uint32_t cmd_busy;            /* E_BUSY answers given (control side) */
  uint32_t cmd_late;            /* timed commands applied at once because the waiting list was full */
  uint32_t evt_dropped;         /* records any ring refused (the oldest is kept; CLOCK records carry this counter) */
  uint32_t reanchors;           /* process calls whose frame0 was not the expected one */
  uint32_t song_pending;        /* snapshots published and not yet adopted (0 .. THUNDER_LIVE_SONG_RING) */
  uint32_t session_full;        /* 1: SeqSession::sessionFull(): the PLAY's registries passed 8 MB; a new play starts a fresh session (see song_publish) */
  uint32_t fx_remakes;          /* pump instances made in the audio thread (FxHost::audioRemakes): the one allocation of pump slots */
  uint32_t fx_failed_blocks;    /* effects blocks that failed soft (silence) */
  uint32_t midi_begin_failed;   /* midi_begin returned < 0 (cannot happen with finite arguments): counted; the first one also posts thunder_midi_panic */
  uint32_t midi_may_hang;       /* the MIDI scheduler's may_hang (thunder_midi_stats): the shell should panic */
  uint32_t live_failed;         /* live nodes whose core refused: silent from then on */
  uint32_t live_late;           /* live events that arrived inside the look-ahead */
  uint32_t thread_prepares;     /* times a process call prepared its thread's workspace (1 normally; more: the audio thread changed; 0 in a build that has no per-thread Plaits / Elements workspace to prepare) */
  uint32_t evt_crit_dropped;    /* critical records (STATE, HELD, ERROR, SONG, PADS) the critical ring refused: see EVENTS; also counted in evt_dropped */
  uint32_t cmds_cleared;        /* waiting timed commands dropped by a stop or a play (see TIME) */
  uint32_t cmds_no_seq;         /* bpm / loop / perf commands applied with no sequencer running: dropped and counted here (they are also in cmds_applied) */
  /* APPENDED by C2 (the `size` rule; all zero without F_CHAINS). The audio side's, published once a quantum like the rest: */
  uint64_t chains_blocks;       /* node blocks run (one per node per quantum) */
  uint64_t chains_failed_blocks;/* blocks in which the engine failed: that track's output is silence for the block (the buses are cleared, as the worklet's catch does) */
  uint64_t chains_events;       /* chc / tempo events applied to the nodes */
  uint64_t chains_events_dropped;/* events that found the host's 4096-event queue full (the newest is dropped) */
  uint64_t chains_events_bad;   /* events with a track / switch / time / value that cannot be applied */
  uint64_t chains_chc_no_node;  /* chc events for a track that has no node (the page: nothing) */
  uint64_t chains_feed_mismatch;/* a feed the mixer handed a node whose track is not the node's bus map's j-th: cannot happen with a plan from the song; the tests assert 0 */
  /* The control side's (relaxed atomics of the host: any thread reads them): */
  uint32_t chains_nodes;        /* nodes the audio side has now (as of the last quantum) */
  uint32_t chains_plans;        /* plans handed to the audio side (a play's or a publish's) */
  uint32_t chains_refused;      /* plans the host refused whole (the engine refused the patch, or it was over budget): the call SUCCEEDED, the song plays with the chains it had (none: dry) */
  uint32_t chains_over_budget;  /* of those, refused for the memory budget */
  uint32_t chains_busy;         /* plan calls answered E_BUSY because a plan was still in flight */
  uint32_t chains_params_stale; /* parameter records the audio side DROPPED because a whole-patch plan (a swap) was committed after they were pushed: the swap carries every value of the song (C2 V3a) */
  /* APPENDED by PS (1 Dec, the pump spare; the size rule; F_EFFECTS): the audio side's, published once a quantum. A resting pump slot wakes by adopting an instance the control side made while it rested (thunder_live_collect makes them),
     so the wake allocates nothing in the audio thread; fx_remakes counts only the instances still made in the audio thread (a wake with no matching spare, a plugin that went bad). */
  uint32_t fx_spare_adopts;     /* wakes that took a spare instance (no allocation in the audio thread) */
  uint32_t fx_spare_dropped;    /* spare requests the ring had no room for (the slot asks again at its next block) */
  /* APPENDED by n1/live-stretch (the size rule; THUNDER_LIVE_CAP_STRETCH). notes_stretched (above) is now only the stretched notes that found NO stretched buffer of their pad and kind. */
  int32_t notes_stretch_exact;  /* audio: stretched notes that played their own stretched buffer (as the page) */
  int32_t notes_stretch_stale;  /* audio: stretched notes that played the nearest tempo's buffer while theirs was being rendered */
  uint32_t stretch_ask_dropped; /* audio: requests for a missing buffer the ring (64) had no room for (the next note asks again) */
  uint32_t stretch_renders;     /* control: stretched buffers rendered */
  uint32_t stretch_refused;     /* control: stretched buffers NOT rendered: over max_pad_bytes, the table (64) full of buffers the plan wants, out of memory */
  uint32_t stretch_buffers;     /* control: stretched buffers in the table now */
  /* APPENDED by n1/live-pad-masks (the size rule). */
  int32_t notes_live_played;    /* audio: notes of a live-engine pad a node sounded (a subset of notes_live). notes_live - notes_live_played: live notes NO node took (a track outside the pad's track mask, a pad
                                   parked with THUNDER_RENDER_LIVE_NO_TRACKS, a fifth track at once on a pump synth / waves pad): silent, never an allocation */
  uint32_t reserved_lpm;        /* 0 */
  uint64_t live_bytes;          /* control: the live-engine nodes of the pool last built (LivePool::padBytes summed; counted against max_pad_bytes with pad_bytes_held, which does not include them). Scales with the pads' track masks */
} thunder_live_stats;
int thunder_live_stats_get(const thunder_live* L, thunder_live_stats* out);

/* ANY thread, wait-free. THE ENGINE OFFSET: *out = (host frame) - (engine frame), the one number that maps the engine's own timeline to the host's (see TIME and MIDI). It is ONE 64-bit atomic that the audio side stores in
   thunder_live_process when it changes (the first call: that call's frame0; every re-anchor, in the call that makes it, even one that completes no quantum), so a read is never torn and never stale for a call that has returned.
   0 before the first process call with frames > 0. May be negative (a backward re-anchor). Returns 0, or E_ARG (NULL handle or out). Works on a dead handle. (it is its own call: two relaxed counters in stats_get could tear it by one quantum.) */
int thunder_live_engine_offset(const thunder_live* L, int64_t* out);

/* ANY. A block of `nfloats` floats (> 0, <= 2^30) from the host's own allocator (`new float[]`: aligned as operator new[] is for float, which is at least alignof(float) and 16 bytes on the 64-bit targets; nothing in the core needs more than alignof(float)), uninitialised, for thunder_live_pad_take (the worklet writes a pad into it and hands it over,
   saving a copy). NULL when it cannot be had (never an abort). Valid until it is given to thunder_live_pad_take (which takes it) or thunder_live_free. It does NOT count against the budget until taken. */
float* thunder_live_alloc(int64_t nfloats);
void thunder_live_free(float* block);   /* ANY. NULL is fine. Only for a block from thunder_live_alloc that was not (successfully) taken */

/* ---- 2. SONG ---------------------------------------------------------------------------------------------------------------------------------------------- */

/* CONTROL. Allocates (parses: a tree of 8.6 to 15.5 times `song_bytes`; builds the Song, the vars, the bus plan; when F_MIDI hands the song's MIDI instruments to the scheduler, which
   parses it again; that scheduler holds at most SIX songs in flight, the audio side frees them as it adopts: SIX publishes with no quantum between (a suspended device) are accepted and the SEVENTH returns E_BUSY with nothing changed, so a shell that lets
   the user edit while the device is suspended retries after audio has run. The scheduler's post is the LAST thing a refused publish could fail on: after ANY returned error the host and the scheduler hold the same song). Publishes the WHOLE song text (ruling D3; there is no patch: Song::load is the only entry, with pageS = true: the text is the page's own S) and its vars
   ({"vtrk":..,"NSLOT":..,"TFX":{..}}; vars == NULL, vars_bytes 0: the defaults). Both are copied; the caller's bytes are free on return. Neither needs a NUL.
   `rev`: the caller's revision number (any int64), echoed in the SONG record when the audio side adopts it.
   WHAT HAPPENS, by state.
     IDLE (no play issued, or stop issued): the host keeps the new Song as the one the next play will use. Nothing is built for the audio side, no session is touched, the call is cheap.
       The SONG record is still posted, at the next quantum.
     PLAYING (a play was issued and no stop): the new Song goes to the PLAY's SeqSession as a SUCCESSOR snapshot (SeqSession::publish, session.h:51) and the audio side adopts it at
       the top of the next quantum (step 2; the Seq that was running hands its state to it: Seq::takeOver). A note already booked is not re-timed (the web has the same limit).
       The bus plan built from the song's chains patch is published beside it and adopted at the same quantum boundary or the next (never earlier than the song); WITH F_CHAINS the mixer's bus plan is set by the chains host's commit alone (see CHAINS) and this one is only freed.
     A PUBLISH WHILE THE PREVIOUS ONE IS NOT ADOPTED YET is queued: up to THUNDER_LIVE_SONG_RING (16) snapshots may wait; at the next quantum top the audio side adopts only the NEWEST;
       the older ones are retired unrun and freed by thunder_live_collect; ONE SONG record, for the newest rev, covers every lower rev adopted in that quantum (core.h's rule). The 17th
       waiting publish is E_BUSY and nothing changed (the registry growth it staged is rolled back).
     SESSION FULL: the PLAY's SeqSession only grows (slots are never reused). When session.bytes() passes kSeqSessionMaxBytes (8 MB) the publish STILL SUCCEEDS; stats.session_full becomes 1
       and an ERROR record (where SESSION_FULL, non-fatal) is posted once. Nothing ends the session by itself; the NEXT PLAY starts a fresh one (its counters restart there). The host
       cannot restart it mid-play without a seam (docs/port/SEQ-TAKEOVER-BUILD-NOTES.md "Choices for the lead": options a / b / c; this contract implements (b)).
   Returns 0, E_ARG (null / empty song, vars_bytes without vars), E_LIMIT (song_bytes > opts.max_song_bytes, vars_bytes > 4 MiB), E_SONG (not a song / vars object; `err` says where, as
   thunder_render_create's; err may be NULL), E_MEMORY, E_BUSY (above). The old Song stays in force on every error. The Song and its snapshots live until adopted, replaced and collected. */
int thunder_live_song_publish(thunder_live* L, const uint8_t* song, size_t song_bytes, const uint8_t* vars, size_t vars_bytes, int64_t rev, char* err, size_t err_cap);

/* ---- 3. PADS ---------------------------------------------------------------------------------------------------------------------------------------------- */
/* THE FLOW. The pad calls STAGE changes on the control side; nothing is audible until thunder_live_pads_publish builds ONE immutable snapshot of everything staged
   (PadsHost::publish, pads_snap.h) and hands it over; the audio side adopts it at the top of a quantum (step 2). A pad that did not change is shared between snapshots, not copied.
   Voices already sounding keep the buffer they started on; a buffer nobody refers to is retired and freed by thunder_live_collect only when no voice slot's board entry names ITS epoch
   (pads_snap.h, ruling D5 refined: exact, per buffer and per voice slot; a long sample on one pad holds only its own buffer). thunder_live_create publishes an EMPTY pads snapshot
   (PadsHost::create(players)), so the pads exist, empty, from the first quantum. A pad whose audio changes LOSES its variations and its chop data (render.h's rule): stage the pad first, then its variations, the chop and the hits.
   The pad calls may be made while a song plays. THE BUDGET: each call that adds bytes is judged BEFORE it allocates against opts.max_pad_bytes with stats.pad_bytes_held (which counts retired
   buffers still waiting for their voices): E_LIMIT, nothing changed, the old pad still current. A replaced pad's old bytes still count until collect frees them, so E_LIMIT can be transient: collect, wait
   for the voices, retry (stats.pad_bytes_retired says how much is waiting). */

/* CONTROL. Allocates. Pad `pad` (0 .. 255) = `frames` samples of l, and of r for a stereo pad (r == NULL: mono), recorded at `rate` Hz (finite, 1 .. 1e6). The samples must be finite (else E_ARG).
   COPIED: the caller's arrays are free on return. frames == 0 removes the pad (l and r may be NULL; its notes are silent). 1 .. THUNDER_LIVE_MAX_PAD_FRAMES frames.
   The same samples, rate and (no) variations as the pad already has: nothing changes. Takes effect at the next thunder_live_pads_publish + the quantum that adopts it.
   Errors: E_ARG, E_LIMIT (budget, frames), E_MEMORY. */
int thunder_live_pad_set(thunder_live* L, int pad, const float* l, const float* r, int64_t frames, double rate);

/* CONTROL. As pad_set, but TAKES OWNERSHIP of `block`, which must come from thunder_live_alloc and hold `frames` floats (mono) or `2 * frames` (stereo: all of L, then all of R), saving the copy
   (section 3.3 of the draft: three copies of a pad per load, one fewer). On 0 the block belongs to the host and must not be touched or freed by the caller. On ANY error the block is STILL the
   caller's (free it or retry). The samples are checked in place (finite). Needs THUNDER_LIVE_CAP_TAKE (PadsHost::setPadTake, new); without it E_UNSUPPORTED and the block is the caller's.
   The identical-data shortcut of pad_set does not apply (the new block is kept, the old pad retired). */
int thunder_live_pad_take(thunder_live* L, int pad, float* block, int stereo, int64_t frames, double rate);

/* LAYERED PADS (THUNDER_LIVE_CAP2_LAYERS). A pad made of 1 .. THUNDER_LIVE_MAX_LAYERS stereo layers of one length and rate, 16-bit, each with one float scale, read by ONE voice, so the layers are sample-locked.
   SOUND: a layer's sample is (float)int16 * scale, read exactly as a float pad's (positions, REVERSE, start offset, pitch, fades, choke, takeover, mix); then its low cut and high cut (12 dB/oct Butterworth),
   then its gain; the layers are summed and go on as a stereo pad does. At gain 1 with both cuts off the filters are bypassed: one layer is bit for bit the float pad holding int16 * scale.
   LIMITS OF A LAYERED PAD: never shaped (CUT / RES / DEC notes play it as it is), never stretched (SYNC notes play it unstretched), no variations (var_set: E_UNSUPPORTED; MUT / GEN notes are silent), and no
   offline render from the host while one is staged (thunder_live_render_snap_make: E_UNSUPPORTED). THUNDER_LIVE_MAX_LAYER_VOICES voices have cuts at once: a layered note beyond that plays with its gains and no cuts.
   STAGING is pad_set's: audible after pads_publish; kit, route and chop calls apply; a replaced pad's voices keep their buffer. Every call makes a NEW pad (no identical-data shortcut), its controls at unity.
   Memory: 4 * frames * n_layers bytes against max_pad_bytes; at most 512 MiB a pad. */
#define THUNDER_LIVE_MAX_LAYERS 9
#define THUNDER_LIVE_MAX_LAYER_VOICES 32
typedef struct thunder_live_layers {
  uint32_t size;                                   /* sizeof(thunder_live_layers) or more (the rest zero) */
  int32_t n_layers;                                /* 1 .. 9 */
  int64_t frames;                                  /* 1 .. THUNDER_LIVE_MAX_PAD_FRAMES; pad_layers_set: 0 removes the pad */
  double rate;                                     /* Hz, 1 .. 1e6 */
  const int16_t* l[THUNDER_LIVE_MAX_LAYERS];       /* planar, as pad_set: `frames` samples each; the first n_layers, both channels, must not be NULL */
  const int16_t* r[THUNDER_LIVE_MAX_LAYERS];
  float scale[THUNDER_LIVE_MAX_LAYERS];            /* finite, |scale| <= 1e6 (1 / 32768 for full scale = 1.0) */
  uint32_t reserved0;                              /* must be 0 */
} thunder_live_layers;
/* CONTROL. Allocates. COPIES the samples. Errors: E_ARG, E_LIMIT (budget, frames), E_MEMORY. */
int thunder_live_pad_layers_set(thunder_live* L, int pad, const thunder_live_layers* layers);
/* CONTROL. As above WITHOUT the copy: the host reads the caller's arrays, which must stay valid and unchanged until release(user) is called. That happens ONCE, on the control thread, inside a later control call
   (a collect) once no voice can read them, or inside thunder_live_destroy; the callback must not call this host. On ANY error nothing is taken and release is never called. release NULL, frames 0: E_ARG. */
typedef void (*thunder_live_release_fn)(void* user);
int thunder_live_pad_layers_take(thunder_live* L, int pad, const thunder_live_layers* layers, thunder_live_release_fn release, void* user);
/* CONTROL. No allocation, wait-free towards the audio thread. One layer's controls: gain 0 .. 4 (linear), low_cut_hz / high_cut_hz (0: off; used clamped to 10 Hz .. 0.45 x the host's rate), ramp_ms 0 .. 60000.
   It addresses the pad AS STAGED (the newest pad_layers call), before or after pads_publish, playing or not. Taken at the next quantum in which the pad sounds: ramped over max(ramp_ms, 5) ms if it was
   sounding, else at once. Every value is replaced by each call; only the newest counts (no ring, never E_BUSY). Kept over retriggers, stop and play; a replaced pad starts at unity: send them again.
   Errors: E_ARG (also: no layered pad there, or no such layer). */
int thunder_live_pad_layer(thunder_live* L, int pad, int layer, double gain, double low_cut_hz, double high_cut_hz, double ramp_ms);

/* CONTROL. The kit entry of a pad (the page's coreKitV(): {choke, syn, rel}); defaults 0, 0, 0. choke 0 .. 255; syn 0 / 1; rel finite 0 .. 60 s. No allocation beyond the next publish. */
int thunder_live_pad_kit(thunder_live* L, int pad, int choke, int syn, double rel);

/* CONTROL. Which player a pad's notes are for: THUNDER_RENDER_ROUTE_SAMPLER 0 / _LIVE 1 / _SF 2 (render.h: all its rules about takeovers and silent pads hold). A live pad of a kind
   that is not built plays its rendered twin only if the host leaves the pad on SAMPLER (ruling D8): the host decides, the core does not fall back by itself. E_ARG for a bad pad / route. */
int thunder_live_pad_route(thunder_live* L, int pad, int route);

/* CONTROL. Allocates. A MUT / GEN variation the host rendered (render.h set_variation: key ii 0 .. 63, kind 'g' / 'm', num 0 .. 255, pad 0 .. 255, `frames` MONO samples of l at `rate`).
   COPIED. The same key replaces; frames == 0 removes. At most THUNDER_RENDER_MAX_VARIATIONS (4096); the budget counts it. Stage the pad first (its audio change drops its variations).
WHAT THE CALLER MAY RELY ON: the host STAGES the variation (a copy, held until the next publish) and builds the pad's snapshot ONCE at thunder_live_pads_publish, so a pad with any number of variations costs ONE copy
   of the pad at publish (plus the variations' own samples, which exist twice between this call and the publish: set all of a pad's variations, then publish once). The budget counts the staged copy at once. Errors: E_ARG (also: the pad has no audio staged), E_LIMIT, E_MEMORY. */
int thunder_live_var_set(thunder_live* L, int ii, int kind, int num, int pad, const float* l, int64_t frames, double rate);

/* CONTROL. The chop data of a pad (render.h CHOP DATA): pad_chop: the pad's loop length in seconds (finite, > 0, <= 1e6; 0 removes); pad_hits: with the instrument's SMODE on, the slice points
   of the pad cut into n_slices (2 .. 64) parts: `count` (1 .. n_slices) seconds each finite in 0 .. 1e6 (count 0 removes). Staged in the snapshot's SeqChop; the Seq reads the new table from the
   next step after adoption (Seq::setChop). Events already stepped (up to `lead` ahead) were cut with the old table. Allocates (hits). Errors: E_ARG, E_MEMORY. */
int thunder_live_pad_chop(thunder_live* L, int pad, double loop_secs);
int thunder_live_pad_hits(thunder_live* L, int pad, int n_slices, const double* pts, int count);

/* CONTROL. SOUNDFONTS (render.h SOUNDFONT PADS: all its rules, limits and the preset fall-back hold; it needs THUNDER_LIVE_CAP_SF, else E_UNSUPPORTED). font_add: the file's bytes (SF2 / SF3) are COPIED and
   parsed: returns the font id 0 .. 63 or a negative code (E_ARG, E_LIMIT, E_FONT, E_MEMORY). font_remove: E_ARG for an unknown id or a font a pad still uses. pad_sf: pad plays font_id preset
   (bank, prog) with `params` (NULL: defaults) and the `keys` list (NULL: every zone); the preset's samples are decoded here, off the audio path, into float32: ON THE WEB THIS IS A LONG STALL
   OF THE AUDIO THREAD (ruling D9: the first release falls back to the JS core for SoundFont songs; the API exists so that the shells and the later Worker route have it). pad_sf does not
   change the route: set THUNDER_RENDER_ROUTE_SF too. pad_sf_clear frees the pad's preset (0 if none). Staged; audible after pads_publish. The decoded PCM and the font count against the budget.
   n1/live-soundfont (the native shells): the preset travels in the pads snapshot like a pad's audio (pads_snap.h: a replaced or cleared preset, and a removed font one of them holds, are freed by collect
   only once no voice reads them). The same font, preset and key list again only stages the new params (no decode: a kit reload is cheap). COST, measured on FluidR3Mono_GM.sf3 (test_live_sf): the font
   25.4 MB once (23.7 MB copy + 1.7 MB tables); a preset its decoded PCM + one 64-byte entry per sample header of the font: the organ (prog 19, every key) 6.3 MB, the piano (prog 0) 15.3 MB for three keys
   and about 191 MB for the whole keyboard, which does not fit a phone's 128 MiB budget (E_LIMIT, nothing changed) unless `keys` limits it. */
int thunder_live_font_add(thunder_live* L, const uint8_t* bytes, size_t n);
int thunder_live_font_remove(thunder_live* L, int font_id);
int thunder_live_pad_sf(thunder_live* L, int pad, int font_id, int bank, int prog, const thunder_render_sf_params* params, const uint8_t* keys, size_t nkeys);
int thunder_live_pad_sf_clear(thunder_live* L, int pad);
/* A FONT MADE READY OFF THE CONTROL THREAD (N5; THUNDER_LIVE_CAP2_FONT_MAKE, caps2 bit 9; docs/port/OWN-FONTS.md). font_add + pad_sf parse and decode on the control thread and decode once per PAD; this is for a font cut down to ONE
   preset (what the page sends of the owner's own files), decoded once for every pad that plays it.
   font_make  ANY THREAD, no handle: parses `bytes` (SF2 / SF3) and decodes the file's FIRST preset, every zone. `room`: the most the result may hold (tables and PCM), else E_LIMIT with nothing kept. The bytes are only read: free them after.
              *out: the font; *held (may be NULL): what it holds. E_ARG, E_FONT (not a SoundFont, or one without a preset), E_LIMIT, E_MEMORY: *out is NULL. It can take seconds for a big compressed font: never on a thread that must answer.
   font_take  CONTROL: the font becomes one of the handle's, counted against max_pad_bytes. Returns its id; from then on it is the handle's (font_remove, pad_sf as above). Negative (E_ARG, E_LIMIT, E_MEMORY): it stays the caller's.
              pad_sf with such an id plays its one preset whatever bank and prog say (the page has already resolved them), needs no `keys` (given: ignored), decodes nothing and costs nothing more: every pad shares the samples.
              They are freed once the font is removed and no voice, pad or render snapshot reads them (font_remove above).
   font_free  ANY THREAD: a font that was not taken. NULL is fine. */
typedef struct thunder_live_font thunder_live_font;
int thunder_live_font_make(const uint8_t* bytes, size_t n, uint64_t room, thunder_live_font** out, uint64_t* held);
int thunder_live_font_take(thunder_live* L, thunder_live_font* f);
void thunder_live_font_free(thunder_live_font* f);

/* CONTROL. LIVE-ENGINE PADS (render.h LIVE-ENGINE PADS: kinds BASS 1, VOX 2, ACID 3, MACH 4, PSYN 5, WAVES 6 (n1/waves-live: the voice with the kit's patch as "waves"); the voice JSON is copied and parsed as thunder_render_set_pad_live parses it; params->track_mask). The pad
   plays its live engine whatever its route (the pad's buffer, e.g. the rendered twin, stays its sound while it has no node). Every change rebuilds the whole live pool on THIS thread (a vox pad: 235 KB a
   masked track, counted against max_pad_bytes with the pads' buffers) and offers it to the audio side, which takes it at the top of a quantum, also while a song plays:
   so a call while a song plays is heard on the next note (THUNDER_LIVE_CAP_LIVE_SWAP, n1/live-swap; notes already sounding keep their old voice until released; while such a tail still sounds, a further change waits for it). The same voice again (kind, mask, bytes): nothing done. Nothing is allocated at a note; the
   replaced pool is freed by a later control call (collect). Errors: E_ARG (pad, kind, JSON, params), E_LIMIT (budget, or JSON over 4 MiB), E_MEMORY. pad_live_clear removes the pad (0 if it had none). */
int thunder_live_pad_live(thunder_live* L, int pad, int kind, const uint8_t* voice_json, size_t n, const thunder_render_live_params* params);
int thunder_live_pad_live_clear(thunder_live* L, int pad);
/* CONTROL. Allocates (one rebuild). n1/live-pad-masks (parity "pad memory"; NEEDS FABLE REVIEW). TRACK MASKS of the live-engine pads, all in ONE rebuild of the live pool: masks[p] (p < n, n 0 .. 256) is pad p's
   new params->track_mask (render.h: 0 all 33 tracks, THUNDER_RENDER_LIVE_NO_TRACKS no node at all, else bit t = track t, 0 .. 32). A pad without a live engine ignores its entry. Every entry is checked first (E_ARG,
   nothing changed). No mask changes: 0, nothing rebuilt. Otherwise the pool is rebuilt and offered as thunder_live_pad_live's (CAP_LIVE_SWAP: also while a song plays; new notes play the new pool from the quantum that
   adopts it, notes already sounding ring out on the old one; while an earlier swap's tail sounds, the offer waits for it). The budget counts the nodes of the NEW masks (a vox pad 235 KB a track instead of 10.9 MB for
   all 33): E_LIMIT / E_MEMORY: every mask as before. A note for a track outside its pad's mask is silent and counted (stats notes_live - notes_live_played); nothing is allocated at a note.
   WHY: the shells (pad_filler.h LiveMaskState) give each live pad only the tracks the song can play it on, and widen a mask here when an edit or a section / phrase PLAY adds a track. A later pad_live of the pad
   passes its mask again in params (the same voice and mask: nothing done). */
int thunder_live_pad_live_masks(thunder_live* L, const uint64_t* masks, int n);

/* CONTROL. Allocates (builds the snapshot: PadsHost::publish). Makes everything staged since the last publish audible: the audio side adopts it at the top of the next quantum and posts a PADS
   record (the snapshot's counter). Nothing staged: 0, nothing published. Errors: E_BUSY (THUNDER_LIVE_PADS_RING snapshots wait: collect and retry), E_MEMORY (nothing published, the staging is kept: retry),
   E_STATE (a dead handle). The snapshot lives until a newer one is adopted and collected. */
int thunder_live_pads_publish(thunder_live* L);

/* CONTROL. Frees what the audio side has given back: retired song snapshots (and, with them, sessions nobody refers to any more), retired pads snapshots, pad buffers whose voices have ended (the epoch
   rule), retired effects plans, spent play plans. Returns the number of objects freed (>= 0), or a negative code (E_STATE: dead). EVERY allocating CONTROL call above calls it first, but a host that makes none
   for a while must call it itself every few milliseconds (a worklet: once per message handler or per 128 blocks): the audio side adopts a new snapshot only while the return ring has room, so a control
   thread that never collects stalls adoption (nothing is lost; the old snapshot keeps playing). No audio work; bounded by what is waiting. */
int thunder_live_collect(thunder_live* L);

/* ---- 4. TRANSPORT ----------------------------------------------------------------------------------------------------------------------------------------- */
/* Each is a command: validated and queued by the CONTROL call, applied by the audio side at the top of a quantum (see TIME). E_BUSY: the ring (THUNDER_LIVE_CMD_RING) is full; see ERRORS. */

#define THUNDER_LIVE_MODE_SONG 0        /* SeqMode::Song */
#define THUNDER_LIVE_MODE_SECT 1
#define THUNDER_LIVE_MODE_PHRASE 2

typedef struct thunder_live_play_opts {   /* the Seq's options (SeqOpts, seq.h) as a PLAY gives them, and what the host needs to start */
  uint32_t size;
  uint32_t reserved0;           /* must be 0 */
  int64_t t0;                   /* the frame the sequencer's first step is due at, on the host's timeline (the page: ctx.currentTime + 0.08 + count-in, as frames; ruling D-1). < 0: the next quantum's start + 0.08 s */
  uint64_t only;                /* has_only: bit t = track t plays (BUS PLAY) */
  int32_t mode;                 /* THUNDER_LIVE_MODE_* */
  int32_t row;                  /* the row PLAY starts on (below the top: CHASE) */
  int32_t track, sect, phrase;  /* sect / phrase mode (sect, phrase -1: none) */
  int32_t has_loop, loop_y0, loop_y1;   /* a loop of song rows / chain rows / steps by mode */
  int32_t has_seed;             /* 1: `seed` is this PLAY's chance seed (o.seed) */
  uint32_t seed;
  uint32_t random_seed;         /* the stream that stands for Math.random (ruling D17): the page sends a Date.now()-derived value; tests pass 0x2545F491 (the golden seed). 0 is taken as the golden seed */
  int32_t has_only;
  int32_t spp;                  /* Song Position Pointer in 16ths for the MIDI Start: 0 .. 16383; -1: the host computes it from `row` (midi_spp_for: it STEPS A SEQ, allocates, control-side) */
  int32_t pdc_mode;             /* latency compensation: 0 off, 1 auto, 2 on (pdc_mode_of); the plan is built here from the song's effects */
  int32_t test_once, test_sim;  /* TEST ONLY (the goldens of tools/seq-golden.mjs are made with once / sim on): SeqOpts::once / sim. 0, 0: a live play's (loops; no sim). A product leaves them 0: nonzero is E_ARG unless the host was created with F_DUMP_STEPS */
  int32_t count_in;             /* REC-NATIVE (THUNDER_LIVE_CAP_COUNT_IN): beats of COUNT-IN, 0 .. 8 (the page's COUNT-IN bars x 4). 0: none (the play exactly as before). n > 0: `t0` (or the next quantum + 0.08 s) is the FIRST
                                   count-in click and the sequencer's first step is due n beats later (60 / the Seq's start tempo each); the n clicks are the metronome's voice (accent on beats 0, 4), at its level, sounding
                                   whatever its mode (the page's countIn clicks with METRONOME off too). A stop drops the clicks still waiting. Above 8 or below 0: E_ARG */
  int32_t reserved1;            /* must be 0 */
} thunder_live_play_opts;

/* CONTROL. Allocates (a fresh SeqSession for this PLAY and its starting Seq, the Players-side plans, the effects plans of the song, the master chain's configuration, the PDC plan) and uses the LAST
   PUBLISHED song and vars. Then queues the play command (BEFORE it publishes the snapshot, and the audio side holds every adoption back until the play that owns the new session has started: an older play's runner never meets the new session's unstarted Seq); the play CLEARS the waiting list of timed commands when it starts (stats.cmds_cleared); at the top of the next quantum the audio side (1) adopts the new snapshot (the runner starts on its Seq: SeqRunner::start; a Seq that was running is
   dropped, its voices are NOT cut: the page stops first, or calls stop_track / stop), (2) Seq::setTime(t0), (3) mixer.load(song) at once (every level as the song has it, no ramp) + songLanesReset + clockStop,
   (4) commits the song's track and master effects, the master chain configuration and the PDC plan, (5) starts the MIDI scheduler (MidiSched::start(spp, t0), D-1: called by the audio side right after midi_begin of the same quantum (see MIDI), so the Start never lands after the first step), (6) seeds the tempo consumers from Seq::bpm() (SEV_TEMPO is not emitted at the start: seq.cpp:995 emits it only on a change: the mixer's beat clock, FxBank::setBpm, LivePool::tempo), (7) posts a STATE record PLAYING. The seed is applied: Seq options as given, `chop` = the current pads snapshot's table (set again every
   quantum by PadsHost::beginQuantum). The host's own rules (ruling D-4): Players::setDropLate(true) is set once at create: a note more than 0.15 s late is not played (counted in stats.notes_late).
   NO `at`: t0 is the time. A t0 already past is caught up by the runner (skip). A t0 more than `lead` ahead waits (the runner steps when the next step is within lead).
   Errors: E_STATE (no song published; an effects plan staged by fx_plan and not committed; a dead handle), E_ARG (bad field), E_LIMIT (a song that needs more nodes / voices than the budget), E_MEMORY,
   E_BUSY (ring full: the SeqSession built for it is discarded; retry rebuilds it). The caller's `o` is copied. */
int thunder_live_play(thunder_live* L, const thunder_live_play_opts* o);

/* CONTROL. STOP. Queues the stop. Applied at the quantum containing `at` (THUNDER_LIVE_NOW: the next), and it CLEARS the waiting list of timed commands (stats.cmds_cleared): SeqRunner::stop; Players::stopAll(at) (every voice of every pool lets go at `at`, booked notes are taken back);
   mixer.songLanesReset() + clockStop(at); the Seq is dropped and PadsHost::seqGone() is called at the top of the next quantum, before beginQuantum (step 2); the MIDI scheduler is stopped (MidiSched::stop(t0): all notes off, CLEAR, clock Stop: D-2; applied right after midi_begin of the quantum that holds `at`, with that QUANTUM'S START as its time, so up to 127 frames (2.6 ms at 48 kHz) before `at`, while the voices stop at `at`; see MIDI); a STATE record STOPPED. The host goes IDLE (THE STATE MACHINE). Effects tails are NOT cut.
   A song_publish issued after this call returns no longer reaches the sequencer. Stop on an IDLE host: 0, harmless (it still stops MIDI). The silence never waits for the core: a host also mutes its own output. */
int thunder_live_stop(thunder_live* L, int64_t at);

/* CONTROL. EXACT STOP: arms SeqRunner::hold() (runner.h:37) at `at`. The first step at a pattern edge (a new song row, or the same row again) is not played; the runner drops the sequencer and the audio side posts a
   HELD record with that step's time and the positions of the tracks, and the state becomes HELD. Voices ring out. The page then decides (usually: thunder_live_stop). Armed with no sequencer: the flag is set anyway. */
int thunder_live_hold(thunder_live* L, int64_t at);

/* CONTROL. The loop (with no sequencer running the command is dropped and counted in stats.cmds_no_seq) (Seq::setLoop, seq.h:146: rows clamped to the mode's range): has 0 / 1, y0 .. y1. Applied at `at`; the sequencer takes it at its next step. E_ARG: y0 > y1 or negative. */
int thunder_live_loop(thunder_live* L, int has, int y0, int y1, int64_t at);

/* CONTROL. The tempo (with no sequencer running the command is dropped and counted in stats.cmds_no_seq) (Seq::setBpm: a value that is not finite or not > 0 is E_ARG here; one finite and positive is clamped to [1e-3, 1e6] by the Seq and counted in Seq::badSets). Heard from the Seq's next step after `at`. */
int thunder_live_bpm(thunder_live* L, double bpm, int64_t at);

/* CONTROL. The sequencer's look-ahead in seconds, 0.05 .. 2 (SongRenderer::lead). Default 0.25; the page sends 0.25 for the first 1.5 s of a play, then 0.10, 1.2 hidden. NOT the MIDI outbox's (thunder_live_midi_lead). */
int thunder_live_lead(thunder_live* L, double seconds, int64_t at);

/* CONTROL. PERFORM's live state (with no sequencer running the command is dropped and counted in stats.cmds_no_seq): what = THUNDER_LIVE_PERF_XF (v: the crossfader, finite), _MACRO (index 0 .. 7, v finite), _FILL (v 0 / 1). Heard from the Seq's next step after `at`. */
#define THUNDER_LIVE_PERF_XF 0
#define THUNDER_LIVE_PERF_MACRO 1
#define THUNDER_LIVE_PERF_FILL 2
int thunder_live_perf(thunder_live* L, int what, int index, double v, int64_t at);

/* CONTROL. LIVE TRANSPOSE (LXP; THUNDER_LIVE_CAP_LXP). The page's `lxp.st`: semitones added to every note of a KEY FOLLOW instrument (the song's insts[i].kf) before the song's scale snap
   (seq.cpp, the note's nOf; index.html:23998 `lx = kf && o.live ? lxp.st : 0`). Instruments without KEY FOLLOW never move. The page's rule for WHEN (its worklet's `case 'lxp': lxp.st = d.st | 0`,
   core-processor.js:358) is kept: the value is taken at the top of the next quantum (NO `at`: the page's message has none) and read by every note the sequencer BOOKS from then on (steps up to `lead`
   ahead); notes already booked, and voices already sounding, keep the transpose they were booked with. It is a HOST state, not a play's: it is kept while no song plays (the next PLAY starts with it:
   the page's "Live transpose +n (the next PLAY)"), over stop / play / song_publish, and it is never in the waiting list, so a STOP or a PLAY does not clear it. A new handle starts at 0 (the page re-sends
   its value after {t:'engine', up:true}). The page sends whole semitones from -60 to +67 (a key minus 60 or 48); the range here is -128 .. 127, beyond it E_ARG (the JS takes any int; a value the page
   cannot send would only make inaudible pitches). E_BUSY: ring full, nothing changed. Renders (render.h) never transpose: as the page's renders and MIDI files, they use the song as written. */
int thunder_live_lxp(thunder_live* L, int semitones);
#define THUNDER_LIVE_CAP_LXP 0x80000u     /* bit 19: thunder_live_lxp exists and the live sequencer applies it (set in every build) */

/* CONTROL. RESET TRACK (Players::stopTrack, players.h:47: the track's voices in the sampler, SoundFont and live pools let go over 4 ms at max(now, at); a voice booked later never sounds). The page
   republishes the song FIRST (a song_publish), then calls this. track 0 .. 31. */
int thunder_live_stop_track(thunder_live* L, int track, int64_t at);

/* CONTROL. HAND-PLAYED NOTES (n1/note-on; THUNDER_LIVE_CAP_NOTE_ON, bit 25). The page's tapped pad, played key, Synth-page keyboard and MIDI keyboard, played BY THE CORE: the note goes through exactly the path of a song's note
   (Players::note: the pad's route (sampler, SoundFont, live engine), the same voice rule, the cap of four, the choke group), on `track`'s strip, so it sounds through that track's mixer strip, effects, chains and meters. IDLE or
   PLAYING (no song is needed). TRACK TAKEOVER, as the page's coreTake: a mono note (flags bit 0 clear) lets the track's sounding voices (the song's, an earlier hand-played one) go at `at` (4 ms), and so does the pad's choke
   group; the song keeps stepping and its next note on the track plays as usual. A poly note (bit 0) takes nothing over and joins up to four voices.
   note_on: `track` 0 .. 31; `pad` 0 .. kRenderPads-1; `note` 0 .. 127, the pattern's note number (48 plays the pad as recorded: rate 2^((note-48)/12)); `vel` 0 .. 1 (the voice's gain; >= 0.75 is an accent);
   `pan` 0 .. 255 (128 centre; -1: centre); `col` 0 .. 7 names the voice for a later note_off (-1: none); `flags`: bit 0 poly, bit 1 reverse; other bits E_ARG. `at`: a host frame, THUNDER_LIVE_NOW (-1): the next quantum's
   first sample; a future frame is sample-exact like any command (waiting list; a stop clears it). note_off: `track`'s voices let go over their release at `at`; col_mask 0: every voice of the track, else the voices
   started with a column whose bit is set (1 << col). E_ARG a bad argument; E_BUSY ring full (nothing changed). A note whose pad has no buffer / node is silent and counted (stats.notes_no_pad) as a song's would be.
   NOT DONE HERE: the pad flash of a hand-played note (the page flashes its own), recording into the pattern, pump NOTES FROM routing (pmNotes), MIDI-out gear instruments (`mo`), a hand-played MUT / GEN variation. */
int thunder_live_note_on(thunder_live* L, int track, int pad, double note, double vel, int pan, int col, int flags, int64_t at);
int thunder_live_note_off(thunder_live* L, int track, int col_mask, int64_t at);
/* CONTROL. A HAND-PLAYED NOTE WITH A SHAPE (n1/note-on-chop; THUNDER_LIVE_CAP2_NOTE_CHOP, caps2 bit 0). thunder_live_note_on with what a song's note of a SLICES / SYNC instrument, an instrument with a start
   OFFSET or a short synth-slot note carries, so the core plays it on exactly the voice path of such a song note (the sequencer's applyChop result, CHOP-NOTES.md: SH_CHOP ofsSec / durSec and the cut, SH_ST the
   stretched buffer of the pad, the STA `ofs`, SH_REL the release). The HOST computes the shape (the page runs its own applyChop, which is the specification): the core does not look the instrument up, so a note
   needs no song and no chop table. `note` carries the RATE (48 + 12 log2(rate): applyChop's rate, which for a sliced key is not the key's pitch). x == NULL or x->has == 0: exactly thunder_live_note_on.
   Members (each only with its bit in `has`; an unknown bit, a value outside its range or not finite: E_ARG, nothing sent):
     NX_OFS   ofs 0 .. 255: the STA start offset (ofs / 256 of the pad; the voice's own rule; ignored when NX_CHOP is set, as a song note's)
     NX_CHOP  ofs_sec 0 .. 1e6, dur_sec > 0 .. 1e6: play from ofs_sec seconds of the pad (reversed: from the far end of the window) and END at dur_sec / rate after the start (applyChop's cut)
     NX_ST    st_*: the stretch key of a sync 2 / 3 note (the page's ev.st: mode 2 | 3, bpm > 0 .. 1e4, beats > 0 .. 1e6, grain 0 .. 255, sx 0 | 1, and with sx 1: gs 0 .. 1e3, rp 0 .. 255, x 0 .. 255, pt -128 .. 127): the pad's
              stretched buffer for that key, else the nearest tempo's, else the pad unstretched (counted: stats notes_stretch_exact / _stale / notes_stretched, as a song note). Needs NX_CHOP.
     NX_REL   rel > 0 .. 1e6: the note lets go `rel` seconds after its start (the page's short synth-slot note: 0.45 s; a held key sends none and lets go with note_off)
   Audio side: the same LiveCmd as note_on (no other ring, nothing allocated): the members travel in the command. */
#define THUNDER_LIVE_NX_OFS 1u
#define THUNDER_LIVE_NX_CHOP 2u
#define THUNDER_LIVE_NX_ST 4u
#define THUNDER_LIVE_NX_REL 8u
typedef struct thunder_live_note_x {
  uint32_t has;                     /* THUNDER_LIVE_NX_* */
  double ofs;                       /* NX_OFS */
  double ofs_sec, dur_sec;          /* NX_CHOP */
  double rel;                       /* NX_REL */
  int st_mode, st_grain, st_sx, st_rp, st_x, st_pt;   /* NX_ST */
  double st_bpm, st_beats, st_gs;   /* NX_ST */
} thunder_live_note_x;
int thunder_live_note_on_x(thunder_live* L, int track, int pad, double note, double vel, int pan, int col, int flags, int64_t at, const thunder_live_note_x* x);
/* CONTROL. DRY NOTES: a hand-played note with NO TRACK (N1; THUNDER_LIVE_CAP2_DRY, caps2 bit 6). thunder_live_note_on for a sound that belongs to no track: the page's Synth page and its previews. The pad's RENDER plays
   (the sampler; a live-engine or SoundFont pad's buffer too, when it has one) with no strip, no effects, no chains and no song master: its own safety limiter (SAFE_LIM; the LOW LATENCY look-ahead when that is on, taken while
   the bus is quiet), then straight into the output. It is the level of the same pad in a song on a flat track (VOL E0, TRIM 80, PAN 80) with MASTER and OUT at FF and no master processing.
   IT NEEDS NO SONG AND NO PLAY and does not hear them: IDLE or PLAYING, a song the shell's SongFit refused, a pad no track plays. A stop, a play, a track's mute or a reset track leaves it alone (note_off_dry ends it), and
   with no dry note the output is bit for bit what it is without this call. It is not counted in stats.voices / notes*; the DRYLVL record counts it. The idle fade neither fades nor counts it.
   PADS: played after the quantum's pads snapshot is adopted, so a note sent after thunder_live_pads_publish finds the pads of that publish. A pad with no buffer is silent (DRYLVL no_pad).
   voice   0 .. THUNDER_LIVE_DRY_VOICES - 1: the caller names it, for note_off_dry and the TIE. A note on a voice that still sounds lets the old one go (4 ms; a synth pad's release, at most 50 ms; one already in its release keeps that: cut it first to end it) as it starts, and drops the
           notes booked on that voice for its own time or later; voices never affect one another: choke groups, retriggers and mono are the caller's (note_off_dry with cut).
   note, vel, pan, x   as thunder_live_note_on(_x). flags: DRY_REV reverse; DRY_NOLIM the limiter is out of the path (from this note on, until a note without it); DRY_TIE no new note: the voice's sounding note goes to `note`
           over `glide` seconds (0: at once) from the pitch it has then, its level kept (Mono + Legato); nothing sounding: nothing happens; x must have nothing.
   from, glide   from 0 .. 127 with glide > 0: the note starts at `from`'s pitch and slides to `note` in `glide` seconds (0 .. 60). from -1: none.
   release  seconds (0 .. 600): > 0 a synth pad: note_off_dry, NX_REL fade over it (time constant release / 4.6). 0: a drum pad (NX_REL: 50 ms, note_off_dry: 4 ms). The caller gives it: the kit's own value is not looked up.
   at       a host frame or THUNDER_LIVE_NOW. A future one is booked in the voice at once (sample-exact, not in the waiting list): several may wait on one voice, sent in time order, each ending the one before it as it starts.
            Booked in engine frames: after a re-anchor (a gap in the host's timeline) a booked note comes later by the gap, unlike a command in the waiting list.
   SOUNDFONTS (N5; THUNDER_LIVE_CAP2_DRY_SF): with DRY_FONT a pad that has a SoundFont preset in the adopted pads plays the preset as a song note does: the zones of this key and level, its loops, envelopes and filter, the pad's own level.
           `release` only says whether it is a synth pad (> 0: it holds; 0: a looping zone lets go after the pad's Max len); the let-go is the font's release. TIE moves the pitch in the zones that sound. A key with no zone is silent (counted
           in DRYLVL no_pad). x: NX_REL and NX_OFS are taken (OFS has no effect, as in a song); NX_CHOP and NX_ST play the buffer. No preset for the pad: the buffer, as without the flag.
   note_off_dry: what the voices whose bit is set (1 << voice) sound at `at` lets go: over its release, notes booked for later stay; or with cut 1 in 4 ms, booked notes dropped. Errors: E_ARG, E_BUSY (ring full, nothing changed). */
#define THUNDER_LIVE_DRY_VOICES 32
#define THUNDER_LIVE_DRY_POLY 1u    /* N3: with a pad live here: one of its engine's lanes (a chord); any other pad: no effect */
#define THUNDER_LIVE_DRY_REV 2u
#define THUNDER_LIVE_DRY_NOLIM 4u
#define THUNDER_LIVE_DRY_TIE 8u
#define THUNDER_LIVE_DRY_FONT 16u   /* N5: a pad with a SoundFont preset (pad_sf, published) plays its FONT, not its buffer */
typedef struct thunder_live_dry_note {
  uint32_t size;                    /* sizeof(thunder_live_dry_note) */
  int32_t voice, pad, pan;          /* pan -1: centre */
  uint32_t flags;                   /* THUNDER_LIVE_DRY_* */
  double note, vel, from, glide, release;
  int64_t at;
  const thunder_live_note_x* x;     /* the shape, or NULL */
} thunder_live_dry_note;
int thunder_live_note_on_dry(thunder_live* L, const thunder_live_dry_note* n);
int thunder_live_note_off_dry(thunder_live* L, uint32_t voices, int cut, int64_t at);
/* CONTROL. LIVE ENGINES ON THE DRY PATH (N3; THUNDER_LIVE_CAP2_DRY_LIVE, caps2 bit 7; live/dry_live.h; docs/port/NOTE-ON-BRIDGE.md). After dry_pad_live a dry note on `pad` plays the pad's live ENGINE, not its buffer, at the
   level and with the sound of a song note of it on a flat track (no VOL column); knob changes sent as another dry_pad_live are heard at once in the sounding note. It has nothing to do with pad_live: no song, no kit, no track mask.
   kind, voice_json   as thunder_live_pad_live (THUNDER_RENDER_LIVE_*; a …waves live voice holds its patch as "waves"). bpm 10 .. 999: the tempo while no song plays (a running song's own otherwise).
   THUNDER_LIVE_DRY_LIVE_PADS pads are live at once: one more takes the place of the pad asked for longest ago. The same voice and tempo again: nothing happens (it counts as asked for now).
   Another engine, instrument, File source, lyrics or patch: a new engine; a note sounding on the old one keeps it until it ends. note_on_dry sent after this call returns plays what it was given.
   Notes on such a pad: POLY takes one of its (four) lanes; without it, and always on bass / acid / machine, the note takes the engine over and the pad's other voices let go. TIE is the song's slide (mono notes). `release`
   is not used (the engine has its own); note_off_dry lets go over the engine's release; with cut 1 the pad's sound also fades out in 20 ms, when no other voice's gate is open (a cut booked further ahead than the next quantum only lets go). An off booked for later cannot be brought forward. A booked note (`at`) is taken back by an off before it. vel is the note's level.
   Memory: its own 64 MiB (E_LIMIT; pads asked for before make room first), outside max_pad_bytes. E_ARG, E_LIMIT, E_MEMORY: the pad is not live here any more (its buffer plays); E_BUSY: nothing changed (no process call takes the
   changes): ask again later. thunder_live_waves_edit reaches these pads too: a parameter at once; after any other edit the pad asks for a new dry_pad_live (it is not in thunder_live_dry_pads until then).
   dry_pad_clear: the pad's engine goes, its notes let go; pad -1: every one. dry_pads: the pads live here now (at most cap of them written); returns how many. */
#define THUNDER_LIVE_DRY_LIVE_PADS 4
int thunder_live_dry_pad_live(thunder_live* L, int pad, int kind, const uint8_t* voice_json, size_t n, double bpm);
int thunder_live_dry_pad_clear(thunder_live* L, int pad);
int thunder_live_dry_pads(thunder_live* L, int32_t* pads, int cap);
/* CONTROL. BUFFER PLAYER (N4; THUNDER_LIVE_CAP2_PLAYER, caps2 bit 8; live/dry_player.h; docs/port/NOTE-ON-BRIDGE.md "The buffer player"). A plain sound with no pad and no song: the page's preset and sample browsers, the sample
   editor, a recorded take, the test tone. It plays on the dry bus (DRY NOTES: its limiter, its DRYLVL record), so it needs no song and no play, a stop does not touch it, and it never touches the song.
   player_open    a clip: `ch` 1 or 2 channels of `frames` at `rate` Hz (1000 .. 768000), under the caller's name `clip` (0 .. PLAYER_CLIPS - 1). A clip that had the name goes: what plays it fades in 5 ms. The memory is
                  taken here, once, and is the engine's own; the audio side gives a closed clip back when nothing plays it and a later CONTROL call or collect frees it. All open clips together: PLAYER_BYTES
                  (E_LIMIT), outside max_pad_bytes. E_BUSY: closed clips wait for the audio side (16, or twice PLAYER_BYTES); ask again.
   player_data    frames [off, off + n) of it: `off` a multiple of PLAYER_BLOCK, `n` too unless it ends the clip; little-endian floats, no alignment asked for, copied (a value that is not finite, or beyond 1e4, becomes 0). In ANY order: a
                  sound starts once a tenth of a second from its start is there, and waits, faded out, where data is missing. A block sent twice is taken once. r: only for 2 channels.
   player_close   the clip goes (-1: every one); what plays it fades in 5 ms.
   player_play    plays frames [from, to) of the clip from `pos` on, under the caller's name `voice` (0 .. PLAYER_VOICES - 1). What that voice sounds fades in 5 ms as this one starts (so a play is a seek too). `rate` 0.001 .. 256: 1 plays
                  it at its own pitch. `gain` 0 .. 4, linear; a mono clip is as loud on both sides. flags: PLAYER_LOOP goes round [from, to); PLAYER_NOLIM the limiter is out of the path, as DRY_NOLIM. `tag` comes back in the
                  PLAYER records. `at` a host frame or THUNDER_LIVE_NOW. E_ARG: no such clip, or a range outside it.
   player_stop    the voices whose bit is set (1 << voice) let go at `at`, over `fade` seconds (0 .. 10; one millisecond at least). A second stop, or a play on the voice, can only make it faster.
   LEVEL: a clip at its own rate and gain 1 is its samples, bit for bit, below the limiter's ceiling. No click where a sound starts inside its clip, stops, jumps or ends (dry_player.h). */
#define THUNDER_LIVE_PLAYER_CLIPS 8
#define THUNDER_LIVE_PLAYER_VOICES 16
#define THUNDER_LIVE_PLAYER_BLOCK 16384
#define THUNDER_LIVE_PLAYER_BYTES ((size_t)256 << 20)   /* five minutes in stereo at 96 kHz are 230.4 million bytes */
#define THUNDER_LIVE_PLAYER_LOOP 1u
#define THUNDER_LIVE_PLAYER_NOLIM 2u
typedef struct thunder_live_player_note {
  uint32_t size;                    /* sizeof(thunder_live_player_note) */
  int32_t voice, clip;
  uint32_t flags, tag, rsv;
  int64_t from, to, pos;            /* frames of the clip */
  double rate, gain;
  int64_t at;
} thunder_live_player_note;
int thunder_live_player_open(thunder_live* L, int clip, int ch, int64_t frames, double rate);
int thunder_live_player_data(thunder_live* L, int clip, int64_t off, const void* l, const void* r, int64_t n);
int thunder_live_player_close(thunder_live* L, int clip);
int thunder_live_player_play(thunder_live* L, const thunder_live_player_note* n);
int thunder_live_player_stop(thunder_live* L, uint32_t voices, double fade, int64_t at);
/* CONTROL. LIVE-ENGINE PADS BY HAND: WHICH ARE READY (n1/live-pad-note-on; THUNDER_LIVE_CAP2_LIVE_PAD, caps2 bit 1). A hand-played note (note_on / note_on_x) of a live-engine pad (pad_live) goes the song note's
   own way (Players::note): it plays the pad's ENGINE on `track` only where the pad has a node in the pool the AUDIO SIDE HOLDS (the pad's track mask: pad_live params / pad_live_masks; an offered pool is adopted at
   the top of a quantum, later while an earlier swap's tail still sounds); on any other track it is silent (counted: stats notes_live - notes_live_played). This call says where, so a host sends note_on for a live pad
   only where its engine sounds and plays the key itself elsewhere:
     masks[p] (p < n): bit t (0 .. 32) set = a note for (track t, pad p) plays pad p's live engine now. 0 = pad p is not a live pad of the pool held, or has no node (THUNDER_RENDER_LIVE_NO_TRACKS).
     *gen (may be NULL): moves whenever a mask changed; the same gen = the same masks, so a host polls with masks NULL / n 0 (cheap: no copy) and reads the masks when gen moved.
   Returns the number of pads with a non-zero mask (of all 256, whatever n), E_ARG (n < 0 or above 256, masks NULL with n > 0), E_STATE (a dead handle). Nothing allocates.
   HOW IT KNOWS: the control side keeps the masks of the pool it offered last and of the pool it knows the audio side holds. Only the audio side empties the offer slot, so an empty slot means the last offer was
   adopted (checked here and at the next offer, whose exchange returns null exactly when the one before was taken). Between an adoption and the next call the report is the pool before: a track a newer pool ADDS
   reads as not ready for that moment (the host plays the key itself), and one it REMOVES reads as ready (the shells' masks only widen while a song plays: pad_filler.h liveMaskFor). Parameter updates (same
   kind and mask) change nothing here. Not reported: a node whose core latched a failure (stats live_failed), and a fifth track playing a pump-synth / waves pad at once (four instances: live_pool.h kPsynInsts). */
int thunder_live_live_ready(thunder_live* L, uint64_t* masks, int n, uint32_t* gen);
#define THUNDER_LIVE_CAP_NOTE_ON 0x2000000u   /* bit 25: thunder_live_note_on / thunder_live_note_off exist (set in every build) */

/* ---- 5. MIXER --------------------------------------------------------------------------------------------------------------------------------------------- */

#define THUNDER_LIVE_MIX_VOL 0     /* MixKey::Vol (track 0 .. 31; 32 = MASTER VOL) */
#define THUNDER_LIVE_MIX_TRIM 1
#define THUNDER_LIVE_MIX_PAN 2
#define THUNDER_LIVE_MIX_MUTE 3    /* value 0 / 1 */
#define THUNDER_LIVE_MIX_SOLO 4    /* value 0 / 1 */
#define THUNDER_LIVE_MIX_OUT 6     /* MixKey::Out (track 32 only: OUT). 5 (Send) is not a thing this mixer has: E_ARG */

/* CONTROL. mix.set (CORE-BRIDGE section 3): Mixer::set(MixSet) (mix.h:80-90). track 0 .. 32. THE VALUE RANGE IS PER KEY, as the mixer takes it (mix.h:84 "00..FF"; mix.cpp mix_curve, mix_track_gain,
   mix_trim_gain, mix_pan): VOL, TRIM, OUT 0 .. 255 (finite; the mixer clamps); PAN 0 .. 255 with 128 the centre (mix_pan = clamp((v - 128) / 127, -1, +1): a left pan is BELOW 128, never negative); MUTE, SOLO 0 or 1.
   Anything else is E_ARG. MUTE and SOLO are tracks 0 .. 31 only; TRIM and PAN too; the master has VOL and OUT. `ramp` in FRAMES: < 0: the page's law (a 12 ms approach; MASTER VOL jumps), 0: at once,
   > 0: linear over that many frames (the MUTE crossfade). Applied at the quantum containing `at` (a host frame), sample-accurately from there (MixSet::at = engine time of `at`). Mute / solo re-aim the audible
   mask the MIDI scheduler reads each block (gear goes quiet). The same change must also be in the next song text (the Seq reads S.mix for TVA / TPN): the host does not copy it there. Errors: E_ARG, E_BUSY. */
int thunder_live_mix_set(thunder_live* L, int track, int key, double value, double ramp, int64_t at);

/* CONTROL. Allocates. THE PDC PLAN (latency compensation; pdc_plan + Mixer::setDelays, mix.h:117): builds the plan from the song's bus plan and the latency of the effects plans as last COMMITTED (or, for a plan
   staged and not yet committed, as planned), with `mode` (0 off, 1 auto, 2 on), and publishes it; the audio side adopts it at the top of the next quantum and applies it with a 50 ms glide (10 ms when a play starts
   the same quantum); Auto is in force only while PLAYING. It is NOT recomputed by any other call: the page calls it after an fx_commit that changes a pump slot, after a song_publish that changes the chains patch,
   and when the mode changes (play builds it itself). The BUS PLAN has no call of its own: song_publish builds it (bus_plan(song.chainPatch, song.chainOn)) and publishes it beside the song snapshot (a bus EXISTS only
   with a chains host: ruling D1, F_CHAINS; without one the plan only gives solo its chains-aware audible mask). Errors: E_ARG, E_MEMORY, E_BUSY (a plan is waiting; retry), E_STATE (no song published). */
int thunder_live_pdc_set(thunder_live* L, int mode);

/* CONTROL. LOW LATENCY (live pads; owner, 5 Dec): on = 1, off = 0 (the default of a new handle: off). Taken by the NEXT thunder_live_play, never in the middle of a song (it moves the sound by the master's
   look-ahead): that play makes every pump MASTER of the master's effects in pump's low-latency mode (its limiter at 1 ms of look-ahead instead of 5, RESONANCE's 4096-sample STFT left out unless RESONANCE
   is on at that play; a RESONANCE switch during the song is heard from the next play, the latency never moves mid-song) and runs the SAFETY limiter at 1 ms instead of 3 ms. Everything the clock event's
   fx_lat and stats.latency_frames report follows exactly. Track effects, the PDC between tracks and the song's own mastering stages are not touched. A render (thunder_render_*) never has it: exports
   keep the full look-ahead. 48 kHz, BETA-TESTING-ELECTRO: 8763 -> 4379 frames. Errors: E_ARG (on not 0 / 1). Allocates nothing; any time, also while playing (then from the next play). */
int thunder_live_low_latency(thunder_live* L, int on);
/* FADE OUT WHEN IDLE (19 Dec; the page's Settings -> Sound row, shell message idlefade.set {s}). seconds: 0 off, else 1 .. 3600 (the page sends 30, 60 or 300). With the state IDLE (no play), no voice sounding and no
   input for that long, the master output fades to exact silence over 2 s and, once silent, every effect host (the tracks' and the master's) is put to rest (FxHost::setRest: its node hears silence, the sleep rules stop the
   work), so an effect that makes noise on silence cannot run for hours. Any input brings it all back AT ONCE, before the quantum in which the note is voiced: a note on / off, a stop-track, a play, a stop, or this call again
   (the page sends it again, at most once a second, for a key, a touch or a MIDI message of its own; it is the page's "the user did something"). Never while a play runs (also a held or ended one) and never with seconds 0
   (the page sends 0 while it records or monitors an input). Any time; allocates nothing. Errors: E_ARG (seconds out of range). There is no capability bit (all 32 are used): the shells say `idleFade` in their hello. */
int thunder_live_idle_fade(thunder_live* L, int seconds);
#define THUNDER_LIVE_CAP_PSYN 0x20000u   /* bit 17 (step C): thunder_live_pad_live takes THUNDER_RENDER_LIVE_PSYN (render.h: the …pump synths' live twins play live). Set where the pump library is built */
#define THUNDER_LIVE_CAP_PADSET 0x40000u   /* bit 18 (per-pad live update): the shells' bridge message pad.set {slot, voice, rev} exists (hello caps.padSet): ONE pad's voice re-rendered and published through the calls above (pad_take, pad_kit, pads_publish, pad_live / pad_live_clear for that slot). Set in every build; no new core call */
#define THUNDER_LIVE_CAP_LOWLAT 0x100000u   /* bit 20: thunder_live_low_latency exists (set in every build) */
#define THUNDER_LIVE_CAP_CHAINS_SC 0x200000u   /* bit 21 (C3): the chains host plays a patch's sidechain: Sidechain In / Comp and every Source (sck) hear the tracks' own sounds (taps, same quantum) and the Sidechain Out sends (one quantum late), chost.h SIDECHAIN. Set in every build; SongFit no longer refuses a scin / scout song where it is set */
#define THUNDER_LIVE_CAP_FX_SC 0x400000u   /* bit 22 (n1/fx-sidechain-sources): a track / master effect slot whose Source / SC FROM is a track (its own sound, the TRIM output, mono, the same quantum) or a chains send (one quantum late) hears it, as the page's fxKeySync wires it (fxbank.h FX SIDECHAIN SOURCES). Set in every build; SongFit no longer gives `fx-sidechain` where it is set */
/* STRETCH (n1/live-stretch; render/stretch.h). A note of a SYNC GRANULAR / LOOP / OLDSCHOOL instrument (sync 2 / 3, sx) plays its pad STRETCHED, as the page's startNote (rtBuf): the
   stretched buffer is rendered on the CONTROL thread (index.html stretchData / oldschoolData, bit for bit) from the pad's samples and its pad_chop loop, kept with the pads (it counts
   against max_pad_bytes like a pad) and published with them. Which buffers: every stretched instrument of the published song at the tempos the song reaches by itself (its BPM and
   its literal TPO tempos) and at the last thunder_live_bpm tempo, made by song_publish, pads_publish and bpm (bpm renders BEFORE it queues the tempo, so the first note at the new
   tempo finds its buffer); a note whose buffer is still missing (a tempo nobody foresaw: RND on a TPO, ...) asks for it and thunder_live_collect renders it, and meanwhile plays the
   buffer of the nearest tempo with the same settings (stats.notes_stretch_stale), or the pad unstretched when there is none (stats.notes_stretched). A pad with no pad_chop loop
   has no stretch (its notes are not chopped either). Set in every build; no new call. */
#define THUNDER_LIVE_CAP_STRETCH 0x1000000u   /* bit 24 (renumbered on merge: 19 LXP, 21 CHAINS_SC, 22 FX_SC, 23 RESAMPLE) */

/* ---- 6. EFFECTS AND MASTER -------------------------------------------------------------------------------------------------------------------------------- */
/* Need F_EFFECTS (else E_STATE). tfx effects only (ids 0 .. 33 and the JS cores 93 .. 103: fxhost.h); a pump effect (kind 200 and up) is hosted too (FX1: PumpSlot), but a pump slot has no FXV / fx_param yet (a slot whose
   engine is missing is left out, as the JS leaves it out: the sound passes). The track is 0 .. 31 or THUNDER_LIVE_MASTER (the master effects host). */

/* CONTROL. Allocates (makes the effect objects: Fx::operator new is malloc). `slots_json`: the song's slot list for the track (S.tfx[t] / S.mfx: up to 8 objects or null), exactly as FxHost::planFromSong
   reads it (fxhost.h:130), `bpm` the tempo the tempo-locked effects are mapped for. Stages a plan for the track; it is NOT audible until thunder_live_fx_commit. At most ONE staged plan per track: a second fx_plan for a
   track whose plan was not committed is E_STATE (FxHost reuses objects of the previous plan: every plan must be committed, in order). E_UNSUPPORTED: no effects library in this build. Errors: E_ARG, E_STATE, E_MEMORY, E_LIMIT (n above 4 MiB: judged before the parse). */
int thunder_live_fx_plan(thunder_live* L, int track, const uint8_t* slots_json, size_t n, double bpm);

/* CONTROL. Commits the staged plan of the track: queued, and at the top of the quantum containing `at` the audio side calls FxHost::commit (fxhost.h:134): slots in the plan's order, objects of equal key kept (no
   state lost), the others retired. THE OLD PLAN COMES BACK: the plan object is returned through a ring and freed by thunder_live_collect, never on the audio thread. A pump slot may pass the sound for one block. A pump effect ADDED, REMOVED or CHANGED OF TYPE while a song plays is this same pair (n1/live-fx-swap, ctest live_fxswap): the pump instance is made by fx_plan on the control thread, the commit is a pointer swap at the top of a quantum, a changed slot crossfades over 5 ms (a fresh pump slot waits out its own latency first) and the old instance fades as a ghost and is freed by thunder_live_collect, never on the audio thread.
   E_STATE: nothing staged for the track. E_BUSY: ring full (the plan stays staged; retry). */
int thunder_live_fx_commit(thunder_live* L, int track, int64_t at);

/* CONTROL. One parameter set of a tfx slot: the 12 mapped parameters of the slot (FxHost::psetAt, fxhost.h:135: applied by the first block that starts within 64 samples of `at`; `p12` is what fx_map gives for the
   controls; the page's {pset}). slot 0 .. 7. `p12` is copied. Errors: E_ARG, E_STATE, E_BUSY (THUNDER_LIVE_FXPARAM_RING). A slot's ON / OFF is a plan change (a FxEntry with `on`): fx_plan + fx_commit. */
int thunder_live_fx_param(thunder_live* L, int track, int slot, const double* p12, int64_t at);

/* PP (docs/port/PP-NOTES.md). CONTROL. THE KNOBS OF A PUMP OR A MODULAR EFFECT SLOT, at once (THUNDER_LIVE_CAP_FXVALUES; the page's {pset:{slot, pv}} for a pump slot, {pset:{slot, mp}} for a MODFX slot).
   `kind`: THUNDER_LIVE_FXV_PUMP (1) or THUNDER_LIVE_FXV_MOD (2). `v`, `n` doubles, copied: for a pump slot the slot's WHOLE value list in the plugin's own parameter order (pumpPv: the page's `pv`; n = the plugin's
   parameter count, the same n the slot was planned with; each value is stored as a float32, as the page's Float32Array does; the slot's own bypass entry is overwritten by the slot's ON / OFF); for a modular slot
   the module's values in the table's order (the page's `mp`: TFX[k].map(...); n = the effect's control count). The caller maps its controls to these values; the core does not. `slot` 0 .. 7 as in the song's slot list.
   `track` 0 .. 31 or THUNDER_LIVE_MASTER. `at`: as fx_param (THUNDER_LIVE_NOW, or a host frame: applied by the first block that starts within 64 samples of it). Queued on a ring of THUNDER_LIVE_FXVALUES_RING
   records; drained at step 1 after the commands, with the same snapshot rule as fx_param (a record pushed after an fx_commit that the quantum's command loop did not see waits for the next quantum and meets the new chain).
   JUDGED ON THE CONTROL SIDE against the track's LAST PLANNED chain (the last fx_plan, or the plan play() made; staged or committed): E_ARG when the slot is not a hosted slot of that kind there (a tfx slot, a slot
   the plan left out, an empty one), when n is not the planned count, when a value is NaN / infinite (or does not fit a float32 for a pump slot), when `kind` is not 1 or 2, `at` above 2^62, `v` NULL. E_STATE: no
   F_EFFECTS (or a dead handle). E_BUSY: the ring is full, nothing changed, the caller retries after the next process() (live.h ERRORS). Nothing is posted and nothing changes for a tfx slot (use fx_param).
   The audio side applies a record to the chain IN FORCE at that time: a slot that is no longer of that kind then (a later-timed commit changed it) is left as it is. A pump slot that is RESTING (OFF by its own setting)
   stores the values and does not wake: nothing is audible from it, and no instance is made on the audio thread; it is made with them when it is switched on. Values do not change what a plan commits later:
   the page sends the plan's values again with the next fx_plan; a song's own FXV for the same slot still computes from its planned values. */
#define THUNDER_LIVE_FXVALUES_RING 16
#define THUNDER_LIVE_FXV_PUMP 1
#define THUNDER_LIVE_FXV_MOD 2
#define THUNDER_LIVE_CAP_NOTES 0x1000u    /* N1, bit 12: THUNDER_LIVE_MK_NOTES and the NOTES record exist (set in every build; needs F_METERS to be used) */
#define THUNDER_LIVE_CAP_FXVALUES 0x800u   /* bit 11 (bit 10 is M1's THUNDER_LIVE_CAP_METERS2): thunder_live_fx_values exists. Set in every build; without the pump library / with no effects it answers E_STATE / E_ARG as above */
int thunder_live_fx_values(thunder_live* L, int track, int slot, int kind, const double* v, int n, int64_t at);

/* ML (docs/port/MASTER-LEARN-NATIVE.md). THE PUMP WINDOWS: a hold (the page's {phold}) and a window's telemetry feed (the page's {ptel}), so pump MASTER's LEARN and display (and every pump window's listen
   band, audition, LIMIT reset and display) work on the native engine. THUNDER_LIVE_CAP_FXHOLD; all need F_EFFECTS (E_STATE without it).
   fx_hold (CONTROL): pump_hold(kind, a, b, c, d) on the pump effect in slot `slot` (0 .. 7) of `track` (0 .. 31, THUNDER_LIVE_MASTER), applied at the top of the next quantum, between blocks, as the worklet applies a {phold}.
     `fx_type` is the page's slot type string ("pmaster"): the hold reaches the slot only if its pump effect is still of that type then (a plan swapped since: dropped, counted). kind 0 .. 3 (pump_wasm.cpp: 0 listen band,
     1 audition, 2 LIMIT reset loudness, 3 MASTER LEARN: a = 1 start, 2 finish, 3 cancel; any other a is E_ARG: command 4, LOW LATENCY, is the host's own (PumpSlot::giveLowLat), never the page's); a .. d finite (passed as float32). E_ARG: a bad track / slot / kind / number, a type that is not a pump effect, NULL. E_BUSY:
     the command ring is full (nothing changed). A hold that meets the pump gate closed (the control thread making a pump instance that quantum) is retried at the next quanta (at most 64, 8 waiting).
   fx_tel_on / fx_tel_off (CONTROL): a window watches that slot. Up to THUNDER_LIVE_FXTEL_SUBS at once (one per track and slot: a second on for the same slot replaces the first, a fresh feed); E_BUSY beyond, or when the
     command ring is full. `back`: how far the first report of each sample feed reaches into the past (0 .. 32768 samples, as the page's subscribe). `ring_mask`: bit k = send sample feed k (pump_rings; 0 = none,
     the snapshot only). While watched the slot never rests. Off for a slot not watched: OK, nothing done.
   fx_tel_poll (CONSUMER: ONE thread, the one that calls thunder_live_poll): the next report of a watched slot that has not been handed out (the audio side makes one every 1536 frames at 48 kHz, as the worklet's
     12 blocks; the rate scales). Writes the header, up to t_cap floats of the snapshot (pump_tel, out->n_t written) and up to rings_cap samples of the feeds (feed 0's out->ring_n[0] first, then feed 1's ...;
     the newest when they do not fit). Returns 1 (call again), 0 nothing new, E_ARG (NULL, `size` below 8), E_STATE (no F_EFFECTS). A report made for an earlier watching of the slot is never handed out. No allocation, no lock. */
#define THUNDER_LIVE_CAP_FXHOLD 0x4000u   /* bit 14: thunder_live_fx_hold / fx_tel_on / fx_tel_off / fx_tel_poll exist (set in every build) */
#define THUNDER_LIVE_FXTEL_SUBS 4
#define THUNDER_LIVE_FXTEL_RINGS 4
#define THUNDER_LIVE_FXTEL_MAX 1024       /* the most snapshot floats a report holds (pump MASTER: 309) */
typedef struct thunder_live_fx_tel {
  uint32_t size;                          /* sizeof(thunder_live_fx_tel), set by the caller */
  int32_t track, slot, pump_type;         /* the watched slot; its pump type (pump_wasm.cpp's order) */
  uint32_t seq;                           /* the reports of this watching, from 1 (a gap: reports the reader did not take in time) */
  int32_t lat;                            /* the plugin's latency now (pump_latency, samples) */
  int32_t n_t;                            /* snapshot floats written to t */
  int32_t n_rings;                        /* the effect's sample feeds (pump_rings, at most THUNDER_LIVE_FXTEL_RINGS) */
  int32_t ring_n[THUNDER_LIVE_FXTEL_RINGS];     /* samples of feed k written to `rings` (0 for a feed not in ring_mask) */
  uint32_t ring_pos[THUNDER_LIVE_FXTEL_RINGS];  /* feed k's write position after its last sample (pump_ring_pos) */
  uint32_t ring_lost;                     /* samples the reader did not take in time (cumulative for this watching) */
  uint32_t reserved;                      /* 0 */
  double sr;                              /* the engine's sample rate */
} thunder_live_fx_tel;
int thunder_live_fx_hold(thunder_live* L, int track, int slot, const char* fx_type, int kind, double a, double b, double c, double d);
int thunder_live_fx_tel_on(thunder_live* L, int track, int slot, const char* fx_type, int back, uint32_t ring_mask);
int thunder_live_fx_tel_off(thunder_live* L, int track, int slot);
int thunder_live_fx_tel_poll(thunder_live* L, thunder_live_fx_tel* out, float* t, int t_cap, float* rings, int rings_cap);

/* ML-3d (docs/port/MASTER-LEARN-NATIVE.md 3(d)). WHAT pump MASTER LEARNED, back to the song (the web worklet's {pst}: pump_state_get "analysis"). After a LEARN started with fx_hold (kind 3, a = 1) has ended (FINISH sent, or the
   song played and stopped: the plugin finishes by itself at the stop), the CONTROL side reads the plugin's analysis text, but only while the transport is stopped and silent (state IDLE, no live voice: the rule a live-pool swap
   follows), with the pump gate held for that one read (the audio thread passes its pump slots for a quantum or two: inaudible while stopped). A LEARN that ends while a song plays is read at the next stop. CANCEL (a = 3) drops it.
   The reads happen inside thunder_live_collect (and the other control calls that collect). fx_state_poll (ANY thread, one record at a time; it takes a mutex, never on the audio thread): the next text read, 1 written (text
   NUL-terminated, out->len its length), 0 none, E_LIMIT when text_cap <= out->len (the record stays; out->len says the size), E_ARG (NULL, size below 8). The text goes back into the song as the slot's `pst.analysis`;
   a song (or plan) that carries it gives it to a FRESH instance (FxHost::plan: a slot kept by its key keeps its own state). THUNDER_LIVE_CAP_FXSTATE. */
#define THUNDER_LIVE_CAP_FXSTATE 0x10000u  /* bit 16 (moved from 15 on 6 Dec: bit 15 is REC-NATIVE COUNT_IN): thunder_live_fx_state_poll and the reads described above (set in every build) */
typedef struct thunder_live_fx_state {
  uint32_t size;                          /* sizeof(thunder_live_fx_state), set by the caller */
  int32_t track, slot, pump_type;
  char key[16];                           /* "analysis" */
  int32_t len;                            /* the text's length (bytes, without the NUL) */
  int32_t reserved;                       /* 0 */
} thunder_live_fx_state;
int thunder_live_fx_state_poll(thunder_live* L, thunder_live_fx_state* out, char* text, int text_cap);

/* CONTROL. THE MASTER CHAIN (mastering + safety limiter: master_chain_from_song(mst, limiter), chain.h:36). `mst_json`: the song's `mst` object (NULL / n 0: freshMst); `safety`: S.limiter 0 / 1. play already sets the song's own
   configuration at its start; this call is the EDIT while playing (rtRoute): the configuration is parsed here and the audio side applies it at the top of the next quantum (MasterChain::configure keeps the processors'
   states). BUILT IN C++ by U37 P3 (LiveHost::masterConfig: MasterChain::configure at the top of a quantum; a changed latency shows in stats.latency_frames; no PDC path is needed, the PDC plan never reads the master chain): P5 sets THUNDER_LIVE_CAP_MASTER_SWAP. (The sentence below about E_UNSUPPORTED is for a build without it.) Without the cap: E_UNSUPPORTED,
   nothing changes (the page then republishes the song and the chain follows at the next play). Needs F_MASTER (else E_STATE). n above 4 MiB is E_LIMIT; mst_json NULL with n > 0, or `safety` not 0 / 1, is E_ARG. Errors: E_ARG, E_LIMIT, E_MEMORY, E_STATE, E_BUSY (E_UNSUPPORTED never in a P5 build). */
int thunder_live_master_config(thunder_live* L, const uint8_t* mst_json, size_t n, int safety);

/* ---- 6b. CHAINS (F_CHAINS; THUNDER_LIVE_CAP_CHAINS) ---------------------------------------------------------------------------------------------------------- */
/* CHAINS. The song's chains (index.html chainsNode / routeTrack / busSync: one ChainsNode per track that has CHN on and a Chain Out in the patch, every such track heard; mute and solo are the mixer's) play through the
   host exactly as through SongRenderer::setChains (bit for bit for a song played from its start). WHAT THE CONTROL SIDE DOES (in `play` and in a PLAYING `song_publish`; an IDLE publish builds nothing: the next play does): it
   compares the new song's chain patch and CHN flags with those the audio side has (or will have once what is in flight lands) and acts by what differs:
     nothing differs ............................ nothing is made or sent;
     only parameter values (same modules, cables, text) ... the new values go to every node through a fixed ring (no reset, no click: the page's `param` op); a value that does not fit the record is a structural change;
     only the bus plan / the CHN flags ........... a plan that leaves every existing node's patch alone (module state survives) and gives the nodes their new bus maps; plus the parameter values;
     the patch differs otherwise ................. a WHOLE-PATCH SWAP (ruling D4 (a)): every node gets the new patch, its module state is RESET, a click is accepted.
   The plan is committed at the top of the quantum that applies it, BEFORE the song's adoption (step 1 against step 2; or a few quanta before it when the adoption waits for a full return ring: accepted), and the mixer's bus plan
   is set by that commit ONLY. ONE PLAN IS IN FLIGHT at a time: a play or a publish that needs a plan while the previous one has not come back (thunder_live_collect settles it) is E_BUSY with NOTHING changed (retry after the
   next callback, as every edit). A plan the engine refuses (the patch) or that would pass opts.chains_bytes is NOT an error: the call succeeds, the song plays with the chains it had (none: dry), stats.chains_refused counts it
   and the next publish or play tries again. TRANSPORT (the page's chainsTempo): a play sends {tempo = the Seq's, playing true} to every node (startN + 1; a host that was already playing goes through not playing first,
   as the page's tStart does), a stop (and the 0.3 s timer after ENDED, as the page's tStop) {playing false}; HELD keeps playing until the stop; a tempo change reaches the nodes as the sequencer's tempo event. A play and a stop
   clear the events waiting for their quantum. The host starts not playing. EVENTS: the tracker's BYP (chc) and tempo events reach the nodes at the quantum the page's rules give (chost.h EVENTS). SIDECHAIN (C3, THUNDER_LIVE_CAP_CHAINS_SC): taps and sends
   as the page wires them (chost.h SIDECHAIN). THE CHN SWITCH (n1/chn-ramp): a PLAYING song_publish whose plan gives a track a node or takes its node away crossfades the track's dry sound and the chain's
   return over 20 ms, as the page's chnIn / chnOut (linear, from the value now; a node that goes keeps running until its return has faded out); a play's plan is the hard switch, as the page's routing set before it. (Resample takes ARE built: section 6c, thunder_live_resample_poll; the pump spare service is built: thunder_live_collect, C4.) */

/* CONTROL. Moves parameters of the playing chains NOW, before the shell's next song_publish (the page's `chnDiff` ops `param`: {"op":"param","id":"vcf1","name":"cutoff","value":0.4}): `ops_json` is a JSON ARRAY of
   such ops (the page's own shape: id, name, value; other fields are ignored), ALL OR NOTHING. Every node gets every op (each holds the whole patch). The shell still publishes the song afterwards: that publish then finds
   the same values (a parameter change; the same values go to the nodes again, harmless). THE HOST REMEMBERS WHAT chain_edit SENT (since its record of the playing song last moved: up to 256 distinct (module id, param name) pairs) and puts each back to the value of the NEXT published song unless that publish's own diff already carries it: a shell that cancels a gesture and publishes the original values gets the original values on the nodes; a publish that carries the edited value changes nothing more; more than 256 distinct pairs make the next publish a whole-patch plan. A record that was pushed before a whole-patch plan (a swap) was committed is DROPPED by the audio side (stats.chains_params_stale): the swap carries every value of its song. A `param` whose name is `_bn` or `track` is allowed for the module types not refused below, and runs on the audio thread through the engine's allocation-free prepareDerived. `at` must be THUNDER_LIVE_NOW in this version (the parameter is kept for the ABI). Errors: E_STATE (no F_CHAINS, or no chains
   were ever planned for a song: nothing to edit), E_ARG (NULL with n > 0, `at` not NOW, malformed JSON or not an array, an op that is not `param`, an id that is not a module of the playing patch,
   a value that is not a finite number, a module of type trackIn, chainOut, scin or scout: their parameters move the bus plan or the sources and go through a publish), E_LIMIT (n above 1 MiB; an id or a name that does not fit a record, 47 / 31 bytes;
   more ops than the ring can ever hold, THUNDER_LIVE_CHAIN_RING), E_MEMORY, E_BUSY (more ops than the ring has room for right now: retry after the next callback). */
#define THUNDER_LIVE_CHAIN_RING 256
int thunder_live_chain_edit(thunder_live* L, const uint8_t* ops_json, size_t n, int64_t at);

/* ---- 6c. RESAMPLE TAKES (F_CHAINS; THUNDER_LIVE_CAP_RESAMPLE) --------------------------------------------------------------------------------------------- */
/* C4. A …chains Resample module records Bars bars of what reaches it, from the next bar line of the playing song, and hands the take over (the page's worklet: {target:'chains-host', op:'resample', value:{id, L, R, sr,
   bars, tempo, pad, slices, track}}, which index.html resampleIn / resampleApply load into a pad). Here: the audio side records into two buffer pairs made with the module (32 s at most each; nothing is allocated while
   it plays); thunder_live_collect (CONTROL) takes the finished takes out of the nodes and COPIES them (the module's buffers go straight back), keeping, of the takes of one module id still waiting, only the loudest by the
   page's own rule (resampleIn: max |x| over every 7th sample of L and R; strictly louder replaces), so the page's choice is unchanged. At most 8 takes wait in the host and 8 for this call; a take beyond that, or one
   whose copy cannot be allocated, is dropped and counted (`dropped`, cumulative). The page still owns everything after: the 350 ms gather, the pad, the slices, BEATS, Record back to Off (it publishes the song or
   calls chain_edit with rec 0, as for any parameter); until Record goes back to Off the module makes no second take (the web's rule).
   POLL: ANY thread, one take at a time (it takes a mutex, never on the audio thread). 1: the oldest take written: *out filled, `left` / `right` get out->frames floats each (float32, the worklet's Float32Array bits);
   0: none waiting; E_LIMIT: cap_frames < out->frames (*out says the size; the take stays: call again with room); E_ARG: NULL out, size below 8, cap_frames < 0, or cap_frames > 0 with NULL left / right.
   A take is at most 32 s at the engine rate (1 536 000 frames at 48 kHz). */
#define THUNDER_LIVE_CAP_RESAMPLE 0x800000u   /* bit 23 (renumbered on merge: 21 is CHAINS_SC, 22 FX_SC): thunder_live_resample_poll exists and a song whose chains hold a Resample module plays its takes (set in every build) */
typedef struct thunder_live_resample {
  uint32_t size;                /* sizeof(thunder_live_resample), set by the caller */
  int32_t track;                /* the chains node (track 0..31) that recorded it (the page's value.track) */
  char id[48];                  /* the module id, NUL-terminated (value.id) */
  int32_t frames;               /* value.L.length */
  int32_t bars;                 /* 1, 2, 4 or 8 (value.bars) */
  int32_t pad;                  /* io.p.pad | 0 (value.pad) */
  int32_t slices;               /* 0, 4, 8, 16 or 32 (value.slices) */
  double sr;                    /* value.sr: the engine rate */
  double tempo;                 /* value.tempo: the transport tempo when the take ENDED */
  uint32_t dropped;             /* takes dropped so far (cumulative) */
  int32_t reserved;             /* 0 */
} thunder_live_resample;
int thunder_live_resample_poll(thunder_live* L, thunder_live_resample* out, float* left, float* right, int cap_frames);

/* ---- 7. MIDI ---------------------------------------------------------------------------------------------------------------------------------------------- */
/* THE HOST OWNS ITS thunder_midi (F_MIDI): made at create, freed at destroy, NEVER given to the page (a raw pointer the audio side reads is not safe to swap: PICKUP duty D-8 (e)). What the host does itself, in this order:
     song_publish   thunder_midi_set_song(song text) (parsed there; the old one retired by a later control call).
     play           (audio side, step 4, IMMEDIATELY AFTER midi_begin of the quantum that applies the play, before the step loop) MidiSched::start(spp, t0). D-1: the Start never comes after the first step of the Seq.
     every quantum  midi_begin / onStep / midi_end (steps 4 to 6), also quanta without a step; the audible mask and the FX latency (the master chain's + the PDC delay) are taken from the mixer every block.
     stop           (audio side, step 4, immediately after midi_begin, before the step loop) MidiSched::stop(t0): all notes off, CLEAR, clock Stop; forgets last CC values.
     song end       Players::songOver at the end; the MIDI stop follows 0.3 s later (the web's frame() rule) on its own; STATE ENDED is posted at the end, STOPPED at the MIDI stop.
     midi_begin < 0 counted in stats.midi_begin_failed (a debug build asserts); the first one makes the scheduler's OWN panic (MidiSched::panic, on the audio thread: thunder_midi_panic is a control call) and posts one non-fatal ERROR record (WHERE_MIDI).
   WHERE THE DIRECT CALLS SIT, AND P4's DONE-TEST. A posted thunder_midi_start / _stop is applied inside midi_begin (blockBegin, midi_api.cpp:83-90): first setFxLatency / setAudible with this block's figures, then every posted
   command in ring order (apply(): OP_START -> MidiSched::start(spp, now), OP_STOP -> MidiSched::stop(now), midi_api.cpp:70-71), then setBlock; `now` is the quantum's start. The host's direct call is made right after midi_begin
   returns, with the same `now` and the same figures in force, before onStep. It is the posted command's point EXCEPT (1) its place among OTHER posted commands (one the shell posted before the play runs before the Start in both
   paths; one posted after the play is popped by midi_begin before the direct Start here, but after it in the posted path) and (2) stop's `at` (the posted path has none: it stops at the block top; the host stops at the quantum
   containing `at`). It is NOT provable from the code that the two are byte-identical in every case, so P4's DONE-TEST decides it: the record stream (Start, SPP, the first Gear-delayed notes; Stop, CLEAR, note-offs) of the
   direct path must be BYTE-EQUAL to the posted path (thunder_midi_start / _stop posted before the block) for the 18 ledger songs (native/tests/golden/midi-ledger-expect.json, test_midi_ledger.cpp). If it is not,
   THE POSTED PATH IS THE FALLBACK P4 MUST USE: thunder_live_play / thunder_live_stop post thunder_midi_start / _stop themselves, before they queue their own command, and the 0.3 s song-end stop is posted by the CONTROL side
   when thunder_live_collect sees the ENDED record. The contract of this header is the same either way.
   SHIPPED IN P4: THE DIRECT PATH. test_live_midi (ctest live_midi) found the stream byte-equal to the posted path for the 18 ledger songs (and start-midway and loop); the posted fallback was not needed (docs/port/U37-P4-NOTES.md). The ENDED timer's Stop is issued at step 4 of the quantum in which
   t0 >= endStopAt (the same test as the STOPPED record of step 7); a queued Start / Stop pair is applied in the order the commands were applied.
   THE RECORDS' `frame` IS THE ENGINE FRAME (lead's ruling of 24 Nov, verify-p4 finding 2): the engine's own gapless count at the engine rate, EXCLUDING the device's output latency and INCLUDING the core's FX latency (midi.h THE OUTPUT). It is NOT
   a host frame: it equals one only while the offset of TIME is 0 (the first process call had frame0 = 0 and nothing re-anchored). THE WAY TO MAP IT (and the engine frame of any record or time the engine keeps): host frame = engine frame + thunder_live_engine_offset() (one atomic, see there; a gapless shell, whose frame0 always continues the last call, has the offset of its first frame0, 0 when it counts from 0).
   A host frame becomes the host's clock with the CLOCK records (f and wall_ns). Do NOT derive the offset from stats.frames and stats.quanta: those are two separate loads and tear by 128 frames. thunder_live_midi_drain and thunder_midiout_clock_map add no offset (a record booked before a re-anchor would be mapped with the wrong one).
   ORDER AGAINST A SHELL'S OWN MIDI COMMAND (lead's ruling of 24 Nov, verify-p4 finding 5, ACCEPTED): a command the shell posts on the host's thunder_midi (set_port, set_cable, ...) AFTER thunder_live_play and before the quantum that applies the play is popped by midi_begin BEFORE
   the host's direct Start of that quantum; in the posted path (thunder_midi_start posted by the shell) it would run after it. So a port configured after play() is in force for that Start (its SPP is sent). A shell that wants the other order configures before play(). */

/* ANY thread for the call; the handle is used under midi.h's own THREAD rules. Returns the host's thunder_midi, or NULL without F_MIDI. Valid until thunder_live_destroy; the shell passes it to
   thunder_midiout_create (and must free the thunder_midiout BEFORE destroy). The shell's CONTROL thread is the ONE control thread of the handle: it may make the thunder_midi_set_port / set_cable / port_clock /
   release / panic / key_* / raw calls itself (midi.h), as it makes this host's CONTROL calls, never two at once. It must NOT call thunder_midi_set_song / start / stop / set_audible / set_fx_latency
   itself (the host does: song_publish; play; stop; the mixer). */
thunder_midi* thunder_live_midi(thunder_live* L);

/* CONSUMER, one thread: up to cap records in order (thunder_midi_drain): returns how many or a negative code. THE WEB'S page-side sink (ruling D6 A): the worklet drains after each block (step 9) and posts the
   records, once per block and only when non-empty. EXCLUSIVE with thunder_midiout_pump: a shell that runs the core's own MIDI pump (ruling D6 B) never calls this. E_STATE without F_MIDI. */
int64_t thunder_live_midi_drain(thunder_live* L, thunder_midi_msg* out, int64_t cap);

/* CONTROL. The MIDI outbox's look-ahead in seconds, 0.005 .. 1.2 (default 0.060): thunder_midi_set_lead, whose cap goes from 0.5 s to 1.2 s in P4 (ruling D6: a hidden page's lead is 1.2 s). Immediate on the control ring;
   E_BUSY if that ring is full (retry after the next block). Separate from thunder_live_lead on purpose (see the notes). E_STATE without F_MIDI. */
int thunder_live_midi_lead(thunder_live* L, double seconds);

/* ---- 8. EVENTS TO THE HOST -------------------------------------------------------------------------------------------------------------------------------- */
/* ONE consumer thread (any non-audio thread; the worklet's process() after the block in the web). Records are PACKED, little-endian, 8-byte aligned, of the fixed sizes below, the same on wasm32 and 64-bit.
   Every record starts with thunder_live_ev_head; `bytes` is the record's whole size (a reader skips a type it does not know by it); `f` is the frame the event refers to on the host's timeline. Rates (CORE-BRIDGE section 4):
   CLOCK 10 a second, POS 30 a second while playing, METERS at the wanted rate (<= 30), ROWS per tracker row, the others when they happen. TWO RINGS, ONE ORDER. The CRITICAL records (STATE, HELD, SONG, PADS, and an ERROR with fatal = 1: each changes the state machine the page follows, or is the only report of something it must not lose, and at most a few come per quantum) have their own ring of 64 records, so that
   a flood of POS / ROWS / METERS / CLOCK can never push one out; the rest (CLOCK, POS, ROWS, METERS, LATE and every NON-FATAL ERROR: REANCHOR, CMD, SESSION, VOICES; REANCHOR and CMD at most one a quantum) share the big ring (1024 records). thunder_live_poll merges the two by `seq`, so the reader sees them STRICTLY in the order they were posted. A full ring refuses
   the NEWEST record of its kind and counts it (stats.evt_dropped; the next CLOCK carries the total; a critical one is also in stats.evt_crit_dropped): a consumer that stops polling for 64 critical records loses the 65th (a jittery host that re-anchors on every call can no longer cause it), and
   knows it by the gap in `seq` and by the counter. Nothing is dropped silently. A consumer polls at least once every 100 ms (a worklet: once per block or per message). */
#define THUNDER_LIVE_EV_CLOCK 1
#define THUNDER_LIVE_EV_POS 2
#define THUNDER_LIVE_EV_ROWS 3
#define THUNDER_LIVE_EV_METERS 4
#define THUNDER_LIVE_EV_STATE 5
#define THUNDER_LIVE_EV_HELD 6
#define THUNDER_LIVE_EV_SONG 7
#define THUNDER_LIVE_EV_PADS 8
#define THUNDER_LIVE_EV_ERROR 9
#define THUNDER_LIVE_EV_LATE 10
#define THUNDER_LIVE_EV_MAX 320           /* the largest record: poll with cap >= 512 */

typedef struct thunder_live_ev_head {     /* 16 bytes */
  uint16_t type;                          /* THUNDER_LIVE_EV_* */
  uint16_t bytes;                         /* this record's size, header included, a multiple of 8 */
  uint32_t seq;                           /* counts from 1 over all records (a gap = dropped records); poll merges the two rings by it. METERS: the MeterBank's own count is in reserved[0] (as uint32 bits) */
  int64_t f;
} thunder_live_ev_head;

typedef struct thunder_live_ev_clock {    /* 56 bytes (48 before 3 Dec 2026: fx_lat + pad added at the end; a reader that copies `bytes` of an old record sees fx_lat 0). f = the first frame of the quantum that posted it: the page's (frame, time) pair; with wall_ns, the shell's (frame, host clock) pair */
  thunder_live_ev_head h;
  int64_t wall_ns;                        /* the wall_ns of the process call that rendered this quantum (0: unknown) */
  int32_t sr;
  int32_t out_lat;                        /* frames: thunder_live_host_stats */
  uint32_t under;                         /* the host's underrun count (thunder_live_host_stats) */
  uint32_t evt_dropped;                   /* stats.evt_dropped */
  uint32_t late_cmds;                     /* stats.cmd_late */
  int32_t voices;
  int32_t fx_lat;                         /* frames: stats.latency_frames at the time (the master chain's look-ahead + the PDC delay): the sound is this much later than the song's frame; the page adds it to the output latency */
  int32_t pad_;
} thunder_live_ev_clock;

typedef struct thunder_live_ev_pos {      /* 32 bytes. f = the frame the step sounds at. row, step: the highest of the valid tracks (what SeqRunner::pump computes: song row and step), cr: that track's chain row */
  thunder_live_ev_head h;
  int32_t row, step, cr, bpm10;           /* bpm10: the tempo x 10, rounded (Seq::bpm) */
} thunder_live_ev_pos;

typedef struct thunder_live_ev_rowent {   /* 8 bytes: one track's place at a step (SeqPos) */
  int16_t row, cr, step, phrase;          /* phrase -1: none */
} thunder_live_ev_rowent;
typedef struct thunder_live_ev_rows {     /* ROWS (type 3) and HELD (type 6): 24 + 8 * n bytes, n = the number of set bits of `valid` (<= 33). f = the step's time (HELD: the held step's time). Entries follow, ascending by track */
  thunder_live_ev_head h;
  uint64_t valid;                         /* bit t: track t (0 .. 31) has a position; bit 32: the master column */
  /* thunder_live_ev_rowent ent[n] follows */
} thunder_live_ev_rows;

#define THUNDER_LIVE_METER_FLOATS 70      /* kMeterFloats: slots 0 .. 31 tracks, 32 the preview bus, 33 master L, 34 master R: [2s] peak, [2s + 1] rms (meter.h) */
typedef struct thunder_live_ev_meters {   /* 304 bytes. f = the frame at the end of the window. Only with F_METERS and thunder_live_meters_want on */
  thunder_live_ev_head h;
  float a[THUNDER_LIVE_METER_FLOATS];
  float reserved[2];
} thunder_live_ev_meters;

#define THUNDER_LIVE_ST_PLAYING 1         /* play was applied: f = the frame; arg = 0 */
#define THUNDER_LIVE_ST_STOPPED 2         /* the move to IDLE (THE STATE MACHINE): arg 0 by thunder_live_stop, 1 by the 0.3 s MIDI stop after the song's end */
#define THUNDER_LIVE_ST_ENDED 3           /* the sequencer ran out (once per play); f = the sequencer's end time; voices may still sound */
typedef struct thunder_live_ev_state {    /* 24 bytes */
  thunder_live_ev_head h;
  int32_t state, arg;
} thunder_live_ev_state;

typedef struct thunder_live_ev_song {     /* 24 bytes: the audio side now reads song snapshot `rev` from frame f (one for the newest rev adopted in a quantum) */
  thunder_live_ev_head h;
  int64_t rev;
} thunder_live_ev_song;
typedef struct thunder_live_ev_pads {     /* 24 bytes: the audio side now reads pads snapshot number `id` (PadsSnap::id: the publish counter) from frame f */
  thunder_live_ev_head h;
  int64_t id;
} thunder_live_ev_pads;

#define THUNDER_LIVE_WHERE_CMD 1          /* a command was applied at once (waiting list full) or refused when applied */
#define THUNDER_LIVE_WHERE_SESSION 2      /* the PLAY's SeqSession is full (code 0): informational */
#define THUNDER_LIVE_WHERE_REANCHOR 3     /* a process call with an unexpected frame0 (code 0; value = frames skipped, may be negative) */
#define THUNDER_LIVE_WHERE_MIDI 4         /* midi_begin failed (code = its return) */
#define THUNDER_LIVE_WHERE_VOICES 5       /* a voice or event pool overflowed (value = the cumulative count) */
#define THUNDER_LIVE_WHERE_FATAL 6        /* the handle is dead (E_INTERNAL inside): fatal = 1; the page stops, drops the node and uses the JS core (ruling D14) */
typedef struct thunder_live_ev_error {    /* 32 bytes */
  thunder_live_ev_head h;
  int32_t where, code, fatal, value;      /* value: REANCHOR: the frames skipped (negative: backwards); VOICES: the cumulative count; else 0 */
} thunder_live_ev_error;

typedef struct thunder_live_ev_late {     /* 40 bytes: the late / lost counters, cumulative, posted when one changed and at most 4 a second (the playback report's lines) */
  thunder_live_ev_head h;
  uint32_t notes_late;                    /* Players: notes dropped for lateness (> 0.15 s behind: ruling D-4) */
  uint32_t midi_late_notes, midi_late_ticks;   /* the scheduler's late_notes / late_ticks (dropped, never sent in a burst) */
  uint32_t runner_skips;
  uint32_t fx_remakes;
  uint32_t midi_may_hang;
} thunder_live_ev_late;

/* M1 (METERS-DESIGN 4.1 / 5a): the effect level and dynamics records. Types 11 and 12; EV_MAX is unchanged (the largest is 152). Only with F_METERS | F_EFFECTS and thunder_live_meters_set (below) watching the track:
   nothing is posted, and nothing is computed, for a track that is not watched. Both go on the big ring, in step 9 after the METERS record of the same quantum, as FxHost's own every-12th-block post (about 31 a second at 48 kHz).
   f = the frame at the end of the quantum that posted them. A full ring refuses the newest and counts it (stats.evt_dropped), as for METERS. */
#define THUNDER_LIVE_EV_FXLVL 11
#define THUNDER_LIVE_EV_FXDYN 12
typedef struct thunder_live_ev_fxlvl {    /* 56 bytes. The track's effects: the peak out of each slot since the last post, linear, max(abs L, abs R) (FxHost::popLevels: the page's {lvl}) */
  thunder_live_ev_head h;
  int32_t track;                          /* 0 .. 31 tracks, 32 (THUNDER_LIVE_MASTER) the master's effects */
  uint32_t slots;                         /* bit k: the chain has a slot k (lvl[k] is its peak; a slot that was off all the time reads 0). The other lvl[] entries are 0 */
  float lvl[8];
} thunder_live_ev_fxlvl;
typedef struct thunder_live_ev_fxdyn_ent {   /* 16 bytes */
  int16_t slot;                           /* the slot number 0 .. 7 */
  int16_t type;                           /* the core's effect type id of that slot now (FxEntry::t; thunder_fx_type_name turns it into the page's type string): the page drops a report whose type is not its slot's */
  float red_db, in_db, out_db;            /* the worklet's own numbers: [reduction dB, level in dB, peak out dB]; -180 for silence (FxDyn::v) */
} thunder_live_ev_fxdyn_ent;
typedef struct thunder_live_ev_fxdyn {    /* 152 bytes. One post of a track's dynamics slots (comp / limiter-like slots and pump COMP, LIMIT, BAND); only when the track has one */
  thunder_live_ev_head h;
  int16_t track;                          /* as FXLVL */
  int16_t n;                              /* 1 .. 8 entries follow in ent[]; the unused tail is zero */
  int32_t reserved;                       /* 0 */
  thunder_live_ev_fxdyn_ent ent[8];
} thunder_live_ev_fxdyn;

/* M3 (METERS-DESIGN 4.1 / 5a, owner's choice (a)): the chains in / out levels of one track. Type 13, ONE record per watched track that has a chains node, on the big ring, in step 9 after the FX records of the same quantum,
   at the spec's chains_hz (default 16 a second when 0, at most 30; paced in whole quanta). Only with F_METERS | F_CHAINS and thunder_live_meters_set with THUNDER_LIVE_MK_CHLVL and the track's bit in chains_tracks: nothing is
   computed and nothing is posted for a track that is not watched; a watched track with no node posts nothing. The peaks are the running max(abs) of each channel since the previous record of that track (the first one after
   watching starts covers one quantum), linear. in = the track's pair as the chains node got it (after the mixer's TRIM), out = the pair after the node. f = the frame at the end of the quantum that posted it. A full ring
   refuses the newest and counts it (stats.evt_dropped). (The design's 280-byte all-tracks record was replaced by this per-track one: the page watches ONE track, and it carries L and R.) */
#define THUNDER_LIVE_EV_CHLVL 13
typedef struct thunder_live_ev_chlvl {    /* 40 bytes */
  thunder_live_ev_head h;
  int32_t track;                          /* 0 .. 31 */
  uint32_t reserved;                      /* 0 */
  float in[2];                            /* peak in, left and right */
  float out[2];                           /* peak out, left and right */
} thunder_live_ev_chlvl;

/* M2 (METERS-DESIGN 4.1 / 5a): the master's mastering meters. Type 14, 248 bytes, on the big ring, in step 9 after CHLVL. Only with F_METERS | F_MASTER and thunder_live_meters_set with THUNDER_LIVE_MK_MASTERM (the page's
   `master:true`): the mastering MasterProcessor (the one the song's mst drives; not the safety limiter) then runs its meters (BS.1770 loudness, peaks, reductions) and one record is posted for each message the
   processor itself makes, about 20 a second (round(sr / 128 / 20) quanta). Unwatched: the processor does none of that work, nothing is posted. Nothing posts while the mastering worklet is not in the path (mst off, or no stage on):
   the page's own master worklet does not exist then either. The numbers are the worklet's own `{meter:{...}}` (linear peaks since the last message; dB for the rest). Differences, so the JSON carries no infinity:
   in_lu / out_lu are -180 when the worklet would say -Infinity (before the first 100 ms block, or silence); a non-finite value of any field is 0 (comp_in -200, lu -180). comp_in is -200 when the compressor is off, as the worklet.
   flags bit 0: sup[] holds the suppressor's 48 band reductions (dB, 20 Hz .. 20 kHz, log spaced); else sup[] is all 0. f = the frame at the end of the quantum that posted it. A full ring refuses the newest and counts it. */
#define THUNDER_LIVE_EV_MASTERM 14
typedef struct thunder_live_ev_masterm {  /* 248 bytes */
  thunder_live_ev_head h;
  float in_pk, out_pk, tp;                /* linear peaks (max(abs L, abs R)) since the last message; tp: the true-peak read-out, held until the processor's resetPeak (not called live) */
  float in_lu, out_lu;                    /* short-term loudness, LUFS (-180: none yet / silence) */
  float comp, comp_in;                    /* compressor gain reduction dB (<= 0, the lowest since the last message), detector level dB (-200 when the compressor is off) */
  float lim;                              /* limiter gain reduction dB (<= 0; 0 when the limiter is off) */
  float load;                             /* the processor's share of real time (0 .. 1+, half-second average; wall clock, not reproducible) */
  uint32_t flags;                         /* bit 0: sup[] is present */
  float sup[48];                          /* suppressor reduction per band, dB */
} thunder_live_ev_masterm;

/* N1 NOTES (PADFLASH-DESIGN 2): the notes a sequencer step dispatched, for the page's pad flashes. Type 15, on the big ring, 24 + 24 * n bytes, n <= THUNDER_LIVE_NOTES_MAX (12): 312 bytes at most, within EV_MAX.
   Only with F_METERS and thunder_live_meters_set with THUNDER_LIVE_MK_NOTES (the page's `notes:true`); nothing is posted, and the audio thread pays one branch per step, without it. One record (or up to 3, when a step has
   more than 12 notes: 36 at most) per step that dispatched at least one note, posted right AFTER that step's ROWS record and BEFORE the step's events are dispatched (so the order the reader sees is ROWS, NOTES). h.f is
   the step's frame (the same f as its ROWS record, a HOST frame like every record's); each entry's `df` is the note's own frame minus h.f (the note's SeqEvent::t, which HUMAN TIME can put a little before the step: negative).
   Which notes: every SEV_NOTE with track >= 0 that the step dispatched, whatever the player does with it afterwards: SoundFont and live-engine pads, a note the Players drop as late, and the notes of a MIDI-only
   instrument (flags bit 3: nothing sounds in the core, the page flashes them anyway). A note of a virtual track has pad = NPAD + track (no pad element on the page: no flash). `dropped` counts notes NOT reported since the
   subscription went on (cumulative, wraps at 2^32): the 37th and later notes of a step, and every note of a record the full ring refused; a reader sees a gap by the change of `dropped` in the next record.
   ofs / dur, pinned from Players::note / VoicePool::start (voice.cpp: `off = chopOfs ? ... : clamp(ofs, 0, 255) / 256 * dur`): with flags bit 4 (CHOP: the note carries SH_CHOP, the instrument is sliced or synced) ofs is
   the start offset in SECONDS into the pad's sample (SeqEvent::ofsSec, in the unreversed direction: a reversed note, flags bit 0, plays from the far end of that slice) and dur the slice's length in SECONDS (SeqEvent::durSec);
   without bit 4 ofs is the raw STA value 0 .. 255 (the start is ofs / 256 of the pad's length) and dur is 0. A value that is not finite is sent as 0. vel = SeqEvent::gain x 255, clamped; rate = SeqEvent::rate. */
#define THUNDER_LIVE_EV_NOTES 15
#define THUNDER_LIVE_NOTES_MAX 12               /* entries per record: 24 + 12 * 24 = 312 <= THUNDER_LIVE_EV_MAX */
#define THUNDER_LIVE_NOTES_RECS 3               /* records per step: at most 36 notes a step are reported, the rest counted in `dropped` */
#define THUNDER_LIVE_NF_REV 1u                  /* flags: the note plays reversed */
#define THUNDER_LIVE_NF_POLY 2u                 /* polyphonic (SeqEvent::poly) */
#define THUNDER_LIVE_NF_ACC 4u                  /* the accent (SeqEvent::acc) */
#define THUNDER_LIVE_NF_MIDI 8u                 /* the instrument is MIDI-only (nothing sounds in the core) */
#define THUNDER_LIVE_NF_CHOP 16u                /* ofs / dur are seconds (SH_CHOP), else ofs is the raw 0 .. 255 and dur 0 */
typedef struct thunder_live_notent {            /* 24 bytes, one note */
  int32_t df;                                   /* the note's frame minus the record's h.f */
  int16_t track;                                /* 0 .. 31 */
  int16_t pad;                                  /* SeqEvent::pad, -1: none (not a whole number in range) */
  int16_t ii;                                   /* the instrument, -1: none */
  uint8_t flags;                                /* THUNDER_LIVE_NF_* */
  uint8_t vel;                                  /* gain x 255, clamped to 0 .. 255 */
  float rate;                                   /* playback rate (0 when not finite) */
  float ofs;                                    /* see above */
  float dur;                                    /* see above */
} thunder_live_notent;
typedef struct thunder_live_ev_notes {          /* 24 + 24 * n bytes */
  thunder_live_ev_head h;
  uint16_t n;                                   /* entries that follow, 1 .. 12 */
  uint16_t rsv;
  uint32_t dropped;                             /* cumulative notes not reported */
  /* thunder_live_notent ent[n] follows */
} thunder_live_ev_notes;

/* N1 DRYLVL: the dry bus's level (DRY NOTES), about 30 a second while it sounds and one with pk 0 after. Always on. */
#define THUNDER_LIVE_EV_DRYLVL 16
typedef struct thunder_live_ev_drylvl {
  thunder_live_ev_head h;
  float pk;                                     /* the largest |(L + R) / 2| since the last record, before the limiter */
  int32_t voices;                               /* dry voices sounding or booked */
  uint32_t notes, no_pad;                       /* cumulative: notes played and ties that moved one / notes with no pad buffer (or that the sampler refused) */
} thunder_live_ev_drylvl;

/* N4 PLAYER: where a voice of the buffer player is: when it starts, waits for data, goes on, goes round, ends, and ten times a second. h.f is the frame at which this LEAVES the engine (behind the dry bus's limiter); from there on the
   voice moves `inc` clip frames a frame while it plays. A play that takes a voice over ends the old one without a record. A loop's turns are said at most fifty times a second. */
#define THUNDER_LIVE_EV_PLAYER 17
#define THUNDER_LIVE_PLAYER_REFUSED (-1)        /* 48 sounds at once: it does not play */
#define THUNDER_LIVE_PLAYER_ENDED 0
#define THUNDER_LIVE_PLAYER_PLAYING 1
#define THUNDER_LIVE_PLAYER_WAITING 2           /* for data */
typedef struct thunder_live_ev_player {
  thunder_live_ev_head h;
  int32_t voice; uint32_t tag;
  int32_t state, rsv;
  double pos, inc;                              /* clip frames */
} thunder_live_ev_player;

/* ANY thread, once before audio: the host's output latency in frames and its underrun count; the next CLOCK records carry them (core.h thunder_host_stats). */
void thunder_live_host_stats(thunder_live* L, int out_latency_frames, int underruns);

/* CONSUMER. Copies the next whole records, in order, into buf (8-byte aligned; cap >= THUNDER_LIVE_EV_MAX, 512 advised: as many records as fit), and returns the bytes written (0: none). Nothing is allocated. Negative:
   E_ARG (null, cap too small for the next record: it stays queued). */
int thunder_live_poll(thunder_live* L, void* buf, int cap);

/* CONTROL. Switches METERS records on (rate_hz > 0, <= 30: MeterBank::setRate) or off (0). Needs F_METERS (else E_STATE). Queued: applied at the top of a quantum. Meters are the page's graph replacement
   (ruling D15): peak and rms per track and the master, windows of 512 / 1024 samples (meter.h). E_ARG: rate NaN, negative or above 30. E_BUSY. */
int thunder_live_meters_want(thunder_live* L, double rate_hz);

/* M1: CONTROL. The whole metering subscription as one REPLACEMENT state (METERS-DESIGN 4.2 / 5a): the page may re-send it at any time (after hello, after an engine restart); what it leaves out is switched off.
   `size` first (the ABI rule of the other structs). rate_hz: METERS exactly as thunder_live_meters_want (0 off, > 0 and <= 30 on). kinds: THUNDER_LIVE_MK_* bits; CHLVL (M3: see THUNDER_LIVE_EV_CHLVL) works, MASTERM (M2: see THUNDER_LIVE_EV_MASTERM) works. fx_tracks: bit t (0 .. 31) watches track t's effects, bit 32 the master's; with THUNDER_LIVE_MK_FXLVL the watched hosts post FXLVL, with THUNDER_LIVE_MK_FXDYN FXDYN (no cap on the number of
   tracks: the page asks for one). chains_hz: the CHLVL rate (M3; 0 .. 30, 0 = 16 a second). chains_tracks (M3, last field: a caller with the older 32-byte struct passes size 32 and watches no chains track): bit t (0 .. 31) watches
   track t's chains node, used with THUNDER_LIVE_MK_CHLVL (bits above 31: E_ARG). Applied at the top of the next quantum (a NEW command: thunder_live_meters_want alone is unchanged and may still be used alone;
   the later of the two calls wins for the METERS rate). Needs F_METERS (E_STATE otherwise); without F_EFFECTS the FX kinds simply post nothing. E_ARG: NULL, size < 4, a field past our struct that is not zero,
   unknown kinds bits, fx_tracks above bit 32, a rate or chains_hz that is NaN, negative or above 30. E_BUSY: the command ring is full, nothing changed. */
#define THUNDER_LIVE_MK_FXLVL 1u
#define THUNDER_LIVE_MK_FXDYN 2u
#define THUNDER_LIVE_MK_CHLVL 4u      /* M3: the chains in / out peaks of the tracks in chains_tracks */
#define THUNDER_LIVE_MK_MASTERM 8u    /* M2: the mastering processor's meters (needs F_MASTER; no track mask: the master is one) */
#define THUNDER_LIVE_MK_NOTES 16u     /* N1: the NOTES records (THUNDER_LIVE_EV_NOTES; no mask: the page filters by track). Like the other kinds, a REPLACEMENT state: a re-send without it switches the records off */
typedef struct thunder_live_meters_spec {
  uint32_t size;
  uint32_t kinds;               /* THUNDER_LIVE_MK_* */
  double rate_hz;               /* METERS: 0 off, <= 30 */
  uint64_t fx_tracks;           /* bit t: track t's effects (0 .. 31), bit 32: the master's */
  double chains_hz;             /* M3: CHLVL rate, 0 .. 30 (0: 16) */
  uint64_t chains_tracks;       /* M3: bit t (0 .. 31): track t's chains node (CHLVL) */
} thunder_live_meters_spec;
int thunder_live_meters_set(thunder_live* L, const thunder_live_meters_spec* spec);

/* NC: CONTROL. THE METRONOME CLICK, rendered by the core (THUNDER_LIVE_CAP_METRO; PADFLASH-DESIGN 4). A REPLACEMENT state like meters_set: the page sends it when METRONOME / CLICK LEVEL change and at PLAY, and may re-send it at any time.
   `size` first (the ABI rule). mode: 0 off, 1 on (the page's metOn(): METRONOME ALWAYS, or ON WHILE RECORDING with REC on, is decided by the page). level: 0 .. 1 (the page's CLICK LEVEL / 100; the click's peak is level x 0.55 on the
   accent, x 0.35 on the other beats). accent_every: the accent period in beats counted from PLAY (the page: 4; 0 = no accent). The click is a triangle (1568 Hz accent, 1046 Hz otherwise; 2 ms attack, exponential decay to -80 dB at 60 ms,
   the same on both channels) that starts at the sample of its beat (frame = llround(t * sr) of the Seq's beat) and is ADDED to the output after the master chain and the safety limiter (never compressed, never delayed by the PDC, never
   in the meters, never in an offline render). Off (and nothing sounding): the output is bit-identical to a build without it. The beat count runs while it is off, so switching it on mid-song stays on the beat. The count-in is
   thunder_live_play_opts.count_in (THUNDER_LIVE_CAP_COUNT_IN). Applied at the top of the next quantum. No song needed. Errors: E_ARG (NULL, size < 4, a field past our struct that is not zero, mode above 1, level NaN or outside 0 .. 1, accent_every above 64), E_BUSY (command ring full, nothing changed). */
#define THUNDER_LIVE_CAP_METRO 0x2000u    /* bit 13: thunder_live_metro exists (set in every build) */
#define THUNDER_LIVE_CAP_COUNT_IN 0x8000u /* bit 15 (REC-NATIVE; bit 14 is ML's THUNDER_LIVE_CAP_FXHOLD): thunder_live_play_opts.count_in is read (set in every build). A build without it never reads the field (a newer caller's non-zero count_in is E_ARG there by the ABI rule) */
typedef struct thunder_live_metro_spec {
  uint32_t size;
  uint32_t mode;                /* 0 off, 1 on */
  float level;                  /* 0 .. 1 */
  uint32_t accent_every;        /* beats; 0: no accent */
} thunder_live_metro_spec;
int thunder_live_metro(thunder_live* L, const thunder_live_metro_spec* spec);

/* M1: ANY (no handle). The page's type string of a core effect type id (FxEntry::t, thunder_live_ev_fxdyn_ent::type): "comp", "reverb", "flex", a pump effect as the page writes it ("p" + its name: "pcomp"), a MODFX
   effect by its key. NULL for an id the core has no name for. The pointer is to a static string (valid for the life of the process; the first call may build the pump names: do not call it on the audio thread). */
const char* thunder_fx_type_name(int type_id);

/* ---- 10. MIDI CLOCK IN: FOLLOW AN EXTERNAL CLOCK (n1/clock-follow; THUNDER_LIVE_CAP_CLOCK_FOLLOW; docs/port/CLOCK-FOLLOW-NOTES.md) ------------------------------------------------------------------ */
/* The page's `midi.clkIn` (index.html clkIn), in the core. The shell's MIDI reader thread hands the real-time bytes (F8 clock, FA Start, FB Continue, FC Stop) and the Song Position Pointer (F2) to thunder_live_clock_in;
   the AUDIO thread applies them at the top of the next quantum, with the page's rules and numbers:
     TEMPO   timestamps in ms (`ns` / 1e6), the last 49 kept, started again after a gap over 1000 ms; from 25 stamps on bpm = 60000 / (24 * (T[last] - T[0]) / (n - 1)), kept only in 20 .. 400. With a Start running
             the tempo is acted on every 6th tick (a sixteenth), with none on every tick. It is applied like thunder_live_bpm (Seq::setBpm, the exact value, no rounding), from the Seq's next step.
     PHASE   while a play follows the clock (slave, running, a booked beat): ours = Seq::bt + (ta - Seq::btT) * bpm / 60, err = (ticks since Start - 1) / 24 + inOff - ours (beats; ta = `host_frame` less the output latency of thunder_live_host_stats, in the engine's time), and for |err| < 2
             target = bpm * (1 + clamp(err / 2, -lim, lim)), lim 0.08 when |err| > 0.05 else 0.03. An |err| under 1e-9 beats counts as 0 (NOT the page's: it is float noise, and with it a steady clock gives exactly the clock's tempo). A tick with host_frame < 0 has no phase step (the plain tempo). NOT built: the page's Gear-delay term (clkLat).
     SOURCE  the first `src` that sends clock is followed until it has been quiet for 2 s (the page's clkFrom). A different `src` meanwhile is ignored (counted in `ignored`).
     STOP    FC: running ends; if a play follows the clock it is stopped (the STOP command's own code, applied at that quantum); `slave` ends.
     START   FA / FB: the ticks since Start are counted from here, a play still running is stopped, `slave` begins and a play is made FROM THE CONTROL SIDE: a play builds a SeqSession and plans and cannot be built on the
             audio thread. The audio thread latches the request; thunder_live_collect (CONTROL: every shell runs it every few ms, and at the end of every control call) turns it into thunder_live_play with t0 = THUNDER_LIVE_NOW
             (the next quantum + 0.08 s, like a page PLAY), then thunder_live_bpm(the estimate) and the position offset. FB with a Song Position Pointer P (16ths / 4 = beats): the row of thunder_live_clock_plan's table the
             page's songRowAt gives (highest beat <= P + 1e-6; equal beats: the higher row), `inOff = P - that row's beat`; no table or no row: the plan's own row. FA is P = 0. The pointer counts once (F2 only latches).
   WHAT A START PLAYS is thunder_live_clock_plan's options (a SONG play: mode, row, loop, pdc ...; `t0` and `count_in` are ignored: t0 = NOW, no count-in); without a plan, the options of the last thunder_live_play of this host;
   without either, SONG from row 0 with the defaults. The song must be published (else the request is counted in `play_errors` and nothing plays). The ring holds 1024 records (a full ring drops the NEWEST and counts it: `dropped`).
   Thread rules: thunder_live_clock_in has ONE caller thread at a time (the shell's MIDI reader); it never allocates, locks or logs. enable / plan are CONTROL. status is ANY. Allocation-free on the audio side (rt_harness polices it). */
#define THUNDER_LIVE_CAP_CLOCK_FOLLOW 0x4000000u   /* bit 26 (bit 25 is NOTE_ON): thunder_live_clock_* exist (set in every build) */
#define THUNDER_LIVE_CAP_WAVESL 0x10000000u   /* bit 28 (n1/waves-live): thunder_live_pad_live takes THUNDER_RENDER_LIVE_WAVES (render.h: …waves live plays live; docs/port/WAVES-LIVE-NOTES.md). Set in every build */
/* CONTROL. …WAVES LIVE EDITS (n1/waves-live-edits, parity row 88; THUNDER_LIVE_CAP_WAVES_EDIT; docs/port/WAVES-LIVE-NOTES.md "Live edits"). One edit of the waves screen, heard WHILE A SONG PLAYS on every waves live pad
   (thunder_live_pad_live kind 6), as the page's WavesLiveProc applies its {ed} message in place (waves-worklet.js "LIVE EDITS", index.html wvLiveMod). `ed_json` is the page's op object, its own shape:
     {"op":"param","id":"vcf1","name":"cutoff","value":0.4}   {"op":"params","list":[["vcf1","cutoff",0.4], ...]}   PARAMETER edits: no `doc` needed (it is ignored). Each runner of each waves pad gets the values IN PLACE
        (no reset: a held note goes on), heard from the runner's next block (within one quantum). The host writes the values into its copy of the patch too (a later rebuild, and the Level / Bus updates of pad_live, carry
        them). A module id that is not in the patch, a name its type does not have, an entry that is not [string, string, number]: no edit for it, as the page's engine (the call still succeeds).
     {"op":"text"|"add"|"remove"|"connect"|"disconnect"|"rename", ...}, and a `param` / `params` naming `lab` (a SEND / RECEIVE label: another cable set): STRUCTURAL edits. `doc_json` (dn bytes) MUST be the whole patch AFTER the
        edit (the page's WV.live, {modules, cables, ...}); the op itself is only read for its kind. The patch is probed and loaded on THIS thread into a new set of runners a pad, swapped in at the top of a quantum: a
        sounding track crossfades from its old runner to the new one over 5 ms (kWavesSwapFadeS), its held notes started again on the new patch (a fresh patch: envelopes and oscillators start over, as a module the
        page adds starts fresh). Bus / Level / Drive / Tune / Velocity and the knobs carry over. The old runners are freed by a later control call (collect). WHERE IT DIFFERS from the page: the page keeps the state
        of every module the edit does not touch; here the whole patch starts fresh at a structural edit (5 ms crossfade instead of the page's in-place change).
     {"op":"batch","list":[op, ...]} (macros M1): many edits heard as one. Every entry a `param` / `params` (no `lab`): a PARAMETER edit, exactly those values in one `params` (a `doc` that comes with it is ignored, no
        runner is made). Any other patch edit in the list, or more than THUNDER_LIVE_WAVES_EDIT_OPS values: ONE structural edit, `doc_json` the patch after the whole batch. An entry that is not one of the ops above
        (a batch in a batch, `patch`, anything malformed) is skipped, as the page's engine does; none left: 0, nothing done.
   No waves live pad: 0, nothing done. The edits go to the pads' pool in use and to a pool offered and not adopted yet (rebuilt from the edited patch). ALL OR NOTHING. Errors: E_ARG (NULL with n > 0, malformed JSON,
   an op that is not one of the nine, a `params` or a `batch` without a `list`, a structural edit without `doc_json` or with a patch that does not parse or that the engine refuses: nothing changed), E_LIMIT (n or dn above 4 MiB,
   more than THUNDER_LIVE_WAVES_EDIT_OPS entries, the budget: a structural edit needs the new runners while the old ones are still held), E_BUSY (the parameter ring, shared with pad_live's updates, is full: retry after
   the next callback), E_MEMORY. A structural edit is applied after the crossfade of the one before it (a few quanta). */
#define THUNDER_LIVE_CAP_WAVES_EDIT 0x40000000u   /* bit 30 (n1/waves-live-edits; bits 25-29 are taken by NOTE_ON, CLOCK_FOLLOW and open PRs): thunder_live_waves_edit exists (set in every build) */
#define THUNDER_LIVE_WAVES_EDIT_OPS 1024
int thunder_live_waves_edit(thunder_live* L, const uint8_t* ed_json, size_t n, const uint8_t* doc_json, size_t dn);
#define THUNDER_LIVE_CLOCK_ROWS_MAX 512
typedef struct thunder_live_clock_row {   /* one row of the page's block table (blockBeats): the song row and its beat from the block's top */
  int32_t row;                            /* 0 .. 255 */
  int32_t reserved;                       /* must be 0 */
  double beat;                            /* >= 0, finite */
} thunder_live_clock_row;
typedef struct thunder_live_clock_status {
  uint32_t size;                          /* the caller's sizeof, set before the call; fields past it are not written */
  int32_t on;                             /* follow enabled */
  int32_t running;                        /* a Start was seen and no Stop since */
  int32_t slave;                          /* a play follows the clock */
  double ext_bpm;                         /* the last valid estimate (0: none yet) */
  uint64_t ticks, dropped, ignored;       /* clock ticks applied; records the full ring dropped; records from another source */
  uint64_t starts, continues, stops;      /* FA, FB, FC applied */
  uint64_t no_plan, play_errors, req_dropped;   /* a Start played from the defaults (no plan and no earlier play) / play() refused it / the request ring was full */
} thunder_live_clock_status;
/* CONTROL. Follow on / off (the page's `midi.clkIn`; the shells send it with midi.cfg `clockIn`). Applied at the top of the next quantum (the state starts from nothing: no Start seen, no tempo); the ring of clock_in
   opens at once. Off drops what is queued. E_BUSY: command ring full, nothing changed. */
int thunder_live_clock_enable(thunder_live* L, int on);
/* CONTROL. What a Start plays and the page's block table for a Continue. `o`: a thunder_live_play_opts as for thunder_live_play (validated the same way; NULL clears the plan), `rows` / `n`: 0 .. THUNDER_LIVE_CLOCK_ROWS_MAX
   entries (rows NULL with n 0: none). Replaces the previous plan. Errors: E_ARG (bad options, a row outside 0 .. 255, a beat that is negative or not finite, reserved not 0, n out of range), E_MEMORY. */
int thunder_live_clock_plan(thunder_live* L, const thunder_live_play_opts* o, const thunder_live_clock_row* rows, int n);
/* CLOCK-IN thread (one thread at a time). One MIDI message: bytes[0] = F8 / FA / FB / FC (n >= 1) or F2 with its two data bytes (n = 3); any other status is ignored (returns 0). `src`: the input port's token (any
   value; the shell's port token). `ns`: the OS time of the message in nanoseconds (the page's timeStamp * 1e6; the tempo estimate uses the DIFFERENCES, so any monotonic clock). `host_frame`: the host frame being RENDERED when
   the message arrived (the shell's hostFrameAt(ns)); the core takes the output latency off it so that our beat is HEARD with the tick (the page's p2a), or -1 when not known. Returns 0 (queued, or ignored), E_STATE (follow is off or the handle is dead), E_ARG, E_BUSY (ring full: counted, the record is lost). */
int thunder_live_clock_in(thunder_live* L, uint64_t src, const uint8_t* bytes, int n, int64_t ns, int64_t host_frame);
/* ANY thread. Fills `out` (its `size` first; E_ARG for a NULL or a size below 4). */
int thunder_live_clock_status_get(const thunder_live* L, thunder_live_clock_status* out);

/* ---- 11. SCOPE / SPECTRUM SAMPLE TAP (n1/spectrum-tap; THUNDER_LIVE_CAP_SCOPE; docs/port/SCOPE-TAP.md) ------------------------------------------------------------------------------------- */
/* The page's scope, oscilloscope and spectrum screens read the PAGE master with createAnalyser; a native run has no page master. This is the master's SAMPLES for them: the same signal an AnalyserNode on the page master hears
   (after the master chain, the safety limiter and the metronome click), downmixed to mono the way an AnalyserNode does (L + R) / 2. The page makes its own FFT (index.html fftSize 512 .. 4096; the core ships no spectrum).
   AUDIO: while the tap is on, step 8 writes each quantum's mono samples into a ring of THUNDER_LIVE_SCOPE_RING frames (a plain float store, one release store of the write count; no allocation, no lock, no event) and bumps a
   ready counter once per 1 / hz seconds (paced in whole quanta against the engine frame). Off: one branch a quantum. CONSUMER: thunder_live_scope_poll copies the NEWEST `frames` samples when the counter moved since the last poll
   (a lock-free read of the ring with a re-check that the writer did not lap it: it retries from the newest window, and counts a window it could not get in `lapped`). There is no event record on the live rings (a window is up to
   32 KiB: it does not fit THUNDER_LIVE_EV_MAX), exactly as fx_tel_poll and resample_poll; the shells turn a window into the bridge event `scope` (docs/port/SCOPE-TAP.md). */
#define THUNDER_LIVE_CAP_SCOPE 0x8000000u   /* bit 27 (26 is CLOCK_FOLLOW, 25 NOTE_ON): thunder_live_scope_set / thunder_live_scope_poll exist (set in every build) */
#define THUNDER_LIVE_SCOPE_RING 16384       /* frames kept (a power of two); a window is at most half of it */
#define THUNDER_LIVE_SCOPE_MAX_FRAMES 8192
#define THUNDER_LIVE_SCOPE_MIN_FRAMES 128
typedef struct thunder_live_scope_spec {
  uint32_t size;                /* sizeof, set by the caller (the ABI rule: a field past it keeps its default, a field past ours that is not zero is E_ARG) */
  int32_t on;                   /* 0 off, 1 on */
  double hz;                    /* windows a second: 0 (default 20) .. 30 */
  int32_t frames;               /* window length: 0 (default 2048) or THUNDER_LIVE_SCOPE_MIN_FRAMES .. THUNDER_LIVE_SCOPE_MAX_FRAMES */
  int32_t reserved;             /* 0 */
} thunder_live_scope_spec;
/* CONTROL. The whole subscription as one REPLACEMENT state (a re-send replaces; the page may re-send it at any time, after a hello or an engine restart). Applied at the top of the next quantum; turning it on starts a fresh
   ring (a window never holds samples of an earlier watching). No song and no F_METERS needed. Errors: E_ARG (NULL, size < 4, a field past our struct that is not zero, hz NaN / negative / above 30, frames not 0 and outside
   128 .. 8192, reserved not 0, on not 0 or 1), E_BUSY (command ring full, nothing changed). */
int thunder_live_scope_set(thunder_live* L, const thunder_live_scope_spec* spec);
typedef struct thunder_live_scope {
  uint32_t size;                /* sizeof, set by the caller; fields past it are not written */
  int32_t frames;               /* samples written to `mono` (the window length of the spec in force; 0 when none was delivered) */
  int32_t sr;                   /* the engine rate */
  uint32_t seq;                 /* counts windows delivered (a gap = the consumer polled too late for some, harmless) */
  int64_t f;                    /* the HOST frame of the sample after the window's last one (as `f` of every record: live.h TIME) */
  uint32_t lapped;              /* cumulative: windows the writer overwrote while they were read (the newest was delivered instead, or nothing) */
  uint32_t reserved;
} thunder_live_scope;
/* CONSUMER (one thread: the shells' poller). 1: a window was ready since the last call; *out filled and `mono` gets out->frames floats, oldest first (float32, the worklet's Float32Array bits; zeros before the engine
   has run that long). 0: none (off, or no new window yet). E_LIMIT: cap < the window (out->frames says the size; nothing consumed: call again with room). E_ARG: NULL out, size below 8, cap < 0, or cap > 0 with NULL mono.
   Allocates nothing, takes no lock, never touches the audio thread but through atomics. */
int thunder_live_scope_poll(thunder_live* L, thunder_live_scope* out, float* mono, int cap);

/* 11b. PER-TRACK SCOPE TAPS (n1/track-analysers; parity audit 'Track-level analysers'; docs/port/SCOPE-TAP.md 'Per-track taps'). NO new cap bit: it is part of THUNDER_LIVE_CAP_SCOPE's build (the shells' hello says
   `scopeTracks`: THUNDER_LIVE_TSCOPE_SLOTS). What the page's per-track `an` hears (index.html buses[t].an, fftSize 512: `p.connect(an)`): the track's strip AFTER the track effects, VOL / TVL / mute / solo and the pan,
   BEFORE the delay compensation and the master (Mixer::postL / postR, the very block the METERS record's per-track peaks are made from), downmixed (L + R) * 0.5 as meters.cpp feedTrack does. At most
   THUNDER_LIVE_TSCOPE_SLOTS tracks are watched at once, each in its own fixed ring (made with the host); a watch past the slots is E_LIMIT. Tracks 0 .. THUNDER_LIVE_TRACKS - 1 (the page has no analyser on the master column or
   the preview bus). The master tap (section 11) is untouched and independent. AUDIO: a slot that is on does 128 float stores and one release store per quantum plus a counter bump per window; no slot on: one
   branch a quantum; no allocation, no lock, no event record. */
#define THUNDER_LIVE_TSCOPE_SLOTS 4
#define THUNDER_LIVE_TSCOPE_RING 8192          /* frames kept per slot (a power of two); a window is at most half of it */
#define THUNDER_LIVE_TSCOPE_MAX_FRAMES 4096
typedef struct thunder_live_tscope_spec {
  uint32_t size;                /* sizeof, set by the caller (the ABI rule of section 11) */
  int32_t track;                /* 0 .. THUNDER_LIVE_TRACKS - 1 */
  int32_t on;                   /* 0 off (this track stops being watched, its slot is free), 1 on (a watch of this track, or the re-send of one) */
  double hz;                    /* windows a second: 0 (default 20) .. 30 */
  int32_t frames;               /* window length: 0 (default 512, the page's `an`) or THUNDER_LIVE_SCOPE_MIN_FRAMES .. THUNDER_LIVE_TSCOPE_MAX_FRAMES */
  int32_t reserved;             /* 0 */
} thunder_live_tscope_spec;
/* CONTROL. A REPLACEMENT state PER TRACK: on = 1 makes (or replaces the hz / frames of) that track's watch; on = 0 ends it (ending one that is not watched is OK). Applied at the top of the next quantum; a new watch (or a
   changed `frames`) starts a fresh ring. Errors: E_ARG (NULL, size < 4, a field past ours not zero, track outside 0 .. 31, on not 0 / 1, hz NaN / negative / above 30, frames not 0 and outside 128 .. 4096, reserved not 0),
   E_LIMIT (a new watch while every slot watches another track: nothing changed), E_BUSY (command ring full: nothing changed). */
int thunder_live_track_scope_set(thunder_live* L, const thunder_live_tscope_spec* spec);
typedef struct thunder_live_tscope {
  uint32_t size;                /* sizeof, set by the caller; fields past it are not written */
  int32_t track;                /* the track this window is of */
  int32_t frames;               /* samples written to `mono` */
  int32_t sr;                   /* the engine rate */
  uint32_t seq;                 /* counts the windows delivered of THIS watch's slot */
  uint32_t lapped;              /* cumulative for the slot: windows overwritten while read */
  int64_t f;                    /* the HOST frame of the sample after the window's last one */
} thunder_live_tscope;
/* CONSUMER (the same one thread as thunder_live_scope_poll). 1: one window was ready (the next slot, in turn, whose counter moved); *out and `mono` (out->frames floats, oldest first) filled. 0: none. E_LIMIT: cap < the
   window (out->frames, out->track say which; nothing consumed). E_ARG as section 11. Call it again until it returns 0 to drain every slot. Allocates nothing, takes no lock. */
int thunder_live_track_scope_poll(thunder_live* L, thunder_live_tscope* out, float* mono, int cap);
/* ---- 12. CHAINS TELEMETRY: THE CHAINS SCREEN'S LIVE READ-OUTS (n1/chains-readouts; THUNDER_LIVE_CAP_CHAINS_TEL; docs/port/CHAINS-TELEMETRY.md) ------------------------------------------------------------- */
/* What the page's chains worklet reports with `telemetry` on (chains-worklet.js ChainsEngine.telemetry): the live value of every modulated slider (`mods`), the displays of the Meter / Limiter and the dynamics modules
   (`shows`), the jack meters (`jacks`) and the bypassed modules (`byp`). The audio thread keeps them in fixed places of the nodes (running jack peaks per port, the module objects' own accumulators) and, while
   watched, at the rate asked for, copies them into one frame of a triple buffer; chains_tel_poll (CONSUMER: the one thread that calls thunder_live_poll) takes the newest. Nothing is posted while nobody watches.
   Needs F_CHAINS (E_STATE without it). Watching a node also gives it the page's telemetry run list (the modules a Sidechain In or a Scope reads run although no cable leads them to a Chain Out), exactly as the worklet's
   telemetry does.
   chains_tel (CONTROL). on 0: stop watching (a frame already made is not handed out). on 1: watch; `track` -1 watches every track that has a chains node (mods and shows from the first node that has each module, the jacks' loudest
   reading across the nodes, byp the union: the page's rule), 0 .. 31 watches that track's node alone. `rate_hz`: frames per second, 0 (16) or up to 30; a rate that is NaN, negative or above 30 is E_ARG. A re-sent identical
   request changes nothing (the pacing goes on). E_ARG: on not 0 / 1, track outside -1 .. 31, a bad rate. E_BUSY: the command ring is full (nothing changed). Applied at the top of the next quantum.
   chains_tel_poll (CONSUMER, ONE thread; no allocation, no lock): `out->size` must be sizeof(thunder_live_chtel_frame) (E_ARG otherwise: the struct is not extensible in place). Returns 1 with the newest unread frame (older ones
   are dropped, `seq` shows the gap), 0 when there is none, E_ARG, E_STATE (no F_CHAINS). A frame made for an earlier watching is never handed out. THE FRAME (the worklet's shapes): `mods` is the table of the patch's modules in
   patch order (id, and flags bit 0 = bypassed now: the worklet's `byp`); `pars` [mod, name, value] one per modulated parameter (`mods` of the worklet, value as the worklet's io.pm); `shows` [mod, values] for a module whose object has
   a display (every module type whose worklet def has a `show` except the Scope, whose picture does not fit: it has `scopes`, below); `jacks` [mod, dir 0 out / 1 in, port, peak] for each jack that
   carried more than 1e-4 since the last frame (peak rounded to 0.001 and held to 4, as the worklet's; port 'scbus' is the Source bus of a module whose Source is a send or a track). Entries past a limit are dropped and counted
   in `dropped`; a node whose patch differs from the first node's (a swap in flight) is skipped for that frame and counted in `mismatch`. `load` is not here: the page reads the CPU load itself (ncCpu). */
#define THUNDER_LIVE_CAP_CHAINS_TEL 0x20000000u   /* bit 29 (25 NOTE_ON, 26 CLOCK_FOLLOW, 27 SCOPE, 28 WAVESL): thunder_live_chtel_frame / chains_tel_poll exist (set in every build) */
#define THUNDER_LIVE_CHTEL_MODS 512        /* modules of one frame (a patch has up to 1024: the rest are not reported) */
#define THUNDER_LIVE_CHTEL_PARS 256        /* modulated parameters of one frame */
#define THUNDER_LIVE_CHTEL_SHOWS 64        /* displays of one frame */
#define THUNDER_LIVE_CHTEL_SHOWV 10        /* values of one display (10: Life's [x, gen, 8 rows]; n1/chains-show) */
#define THUNDER_LIVE_CHTEL_JACKS 1024      /* jack readings of one frame */
#define THUNDER_LIVE_CHTEL_ID 40           /* a module id (NUL-terminated, at most 39 bytes: a longer id is not reported) */
typedef struct thunder_live_chtel_mod { char id[THUNDER_LIVE_CHTEL_ID]; uint32_t flags; } thunder_live_chtel_mod;                      /* flags bit 0: bypassed now. 44 bytes */
typedef struct thunder_live_chtel_par { uint16_t mod; uint16_t pad0; uint32_t pad1; char name[24]; double v; } thunder_live_chtel_par;   /* mod = index into mods[]. 40 bytes */
typedef struct thunder_live_chtel_show { uint16_t mod; uint16_t n; float v[THUNDER_LIVE_CHTEL_SHOWV]; } thunder_live_chtel_show;       /* n values of v. 44 bytes */
typedef struct thunder_live_chtel_jack { uint16_t mod; uint8_t dir; uint8_t pad; char port[16]; float peak; } thunder_live_chtel_jack;   /* dir 0 out, 1 in. 24 bytes */
/* n1/chains-scope: a Scope's picture (the worklet's 515-number show(), which does not fit a display entry): its last whole sweep, 128 columns of [lowA, highA, lowB, highB] as raw floats (the JSON applies the
   worklet's filter: not finite or outside +-1e6 -> 0, rounded to 0.001), the sweep number, B patched (1 / 0) and the Time the sweep was taken at. 2064 bytes. A picture is in a frame when its sweep number changed
   since the last one sent, at the first frame of a watching, and every 16 frames otherwise (a frame the reader missed); a frame without it means "the same picture" (the page redraws only on a new number). */
#define THUNDER_LIVE_CHTEL_SCOPES 8        /* Scope pictures of one frame */
#define THUNDER_LIVE_CHTEL_SCOPEW 128      /* columns of a picture (the worklet's SCOPE_W) */
typedef struct thunder_live_chtel_scope { uint16_t mod; uint16_t has_b; uint32_t seq; double shown; float v[THUNDER_LIVE_CHTEL_SCOPEW * 4]; } thunder_live_chtel_scope;
typedef struct thunder_live_chtel_frame {
  uint32_t size;                          /* sizeof(thunder_live_chtel_frame), set by the caller */
  uint32_t seq;                           /* the frames of this watching, from 1 (a gap: frames the reader did not take in time) */
  int32_t track;                          /* -1: every node merged, else the one watched track */
  int32_t nodes;                          /* nodes whose data is in the frame */
  int32_t n_mods, n_pars, n_shows, n_jacks;   /* used entries of the four arrays */
  uint32_t dropped;                       /* entries left out for want of room (this frame) */
  uint32_t mismatch;                      /* nodes skipped because their patch differs from the first node's (this frame) */
  double sr;                              /* the engine's sample rate */
  thunder_live_chtel_mod mods[THUNDER_LIVE_CHTEL_MODS];
  thunder_live_chtel_par pars[THUNDER_LIVE_CHTEL_PARS];
  thunder_live_chtel_show shows[THUNDER_LIVE_CHTEL_SHOWS];
  thunder_live_chtel_jack jacks[THUNDER_LIVE_CHTEL_JACKS];
  int32_t n_scopes; uint32_t scopes_pad;  /* n1/chains-scope (the frame grew from 60208 to 76728 bytes: a poller built against the old size gets E_ARG) */
  thunder_live_chtel_scope scopes[THUNDER_LIVE_CHTEL_SCOPES];
} thunder_live_chtel_frame;
int thunder_live_chains_tel(thunder_live* L, int on, int track, double rate_hz);
int thunder_live_chains_tel_poll(thunder_live* L, thunder_live_chtel_frame* out);

/* ---- 13. ABLETON LINK FOLLOW (n1/link-engine; THUNDER_LIVE_CAP_LINK_FOLLOW; docs/port/LINK-FOLLOW-NOTES.md) ---------------------------------------------------------------------------------------------- */
/* The page's "ABLETON LINK" block (index.html lkState / lkPlan / lkStarted / lkStopped / lkDrift), in the core. The SHELL owns the Link session (the desktop's LinkSession) and, in its AUDIO CALLBACK, captures the
   session (Link's captureAudioSessionState: real-time safe) and hands one sample to the core with thunder_live_link_audio BEFORE thunder_live_process: Link's beat at the moment the callback's first frame is HEARD
   (Link's own rule: host time + output latency), the tempo, isPlaying and the beat it last changed at, the peer count and whether start/stop sync is on. The core works only in its own frames from there:
     TEMPO   a session tempo that moved by more than 1e-4 from the last one seen is applied to the running Seq at once (Seq::setBpm: the exact value, as thunder_live_bpm; the nudge starts again from 0).
     START   a thunder_live_play while Link is followed starts the song (after its count-in) on Link's grid: the Seq runs at the session's tempo; with peers the song's first beat is the next bar line (quantum, 4)
             at least 100 ms (+ the count-in) ahead; alone it is 100 ms ahead and the core asks the shell to move Link's beat 0 there (thunder_live_link_take kind 1: Link's requestBeatAtTime, alone only, as
             electron/link-session.js; `play` = start/stop sync is on and nothing was playing: isPlaying true at that frame). The play's own t0, when later, is the lower bound instead of now + 100 ms.
     PEER START / STOP (start/stop sync on, not while a MIDI clock plays us)  isPlaying false -> true while nothing plays: a play is made by the CONTROL side (thunder_live_collect, as a clock Start) with the song's first
             beat on the first bar line at or after the beat the peer started on (one less than 60 ms ahead: the next bar after now + 100 ms). What it plays: thunder_live_clock_plan's options, else the last
             thunder_live_play's, else SONG from row 0. true -> false while playing: the STOP command's own code at that quantum. A STOP command of ours while playing asks the shell to stop the session
             (thunder_live_link_take kind 2: isPlaying false at that frame), not when the stop came from a peer.
     DRIFT   once a second while playing: Link's beat at the time of the Seq's newest booked beat, less that beat, wrapped into the bar, in ms; the page's PI (link_follow.h LinkDrift: +-4 % for an error over 1/8
             beat, else +-0.5 %) sets the Seq's tempo to Link's * (1 + nudge). A nudge is not a tempo change (no SEV_TEMPO, the effects' times stay), as the page's.
   Nothing is followed while a MIDI clock plays us (section 10 `slave`: the page's lkLive), while follow is off, or when no sample came for 0.25 s (`live` 0). The shell's Link session itself (enable, our tempo edits,
   the page's link-* messages) is not the core's business.
   Thread rules: enable is CONTROL. link_audio and link_take are AUDIO: the thread that calls thunder_live_process, between two process calls (never inside one); no allocation, no lock, no log. status is ANY. */
#define THUNDER_LIVE_CAP_LINK_FOLLOW 0x80000000u   /* bit 31 (n1/link-engine): thunder_live_link_* exist (set in every build). THE CAPS WORD IS NOW FULL: next caps go in caps2 (thunder_live_caps2, THUNDER_LIVE_CAP2_*) */
typedef struct thunder_live_link_tl {
  uint32_t size;          /* sizeof, set by the caller (the ABI rule) */
  int32_t playing;        /* the session's isPlaying (0 / 1) */
  int64_t frame;          /* the HOST frame `beat` belongs to (normally the frame0 of the process call that follows) */
  double beat;            /* Link's beat at the moment `frame` is heard, quantum `quantum` */
  double tempo;           /* the session tempo, BPM: 20 .. 999 */
  double quantum;         /* beats a bar: 0 (4) or 1 .. 16 */
  double play_beat;       /* Link's beat (same quantum) when isPlaying last changed */
  int32_t peers;          /* other Link apps in the session (0: alone) */
  int32_t sync;           /* start/stop sync is on (0 / 1) */
} thunder_live_link_tl;
typedef struct thunder_live_link_req {
  uint32_t size;          /* sizeof, set by the caller; fields past it are not written */
  int32_t kind;           /* 1 START: alone, Link's beat 0 goes to `frame`; `play`: isPlaying true at `frame`. 2 STOP: isPlaying false at `frame` */
  int64_t frame;          /* HOST frame (heard) */
  int32_t play;
  int32_t reserved;
} thunder_live_link_req;
typedef struct thunder_live_link_status {
  uint32_t size;          /* the caller's sizeof, set before the call; fields past it are not written */
  int32_t on;             /* follow enabled */
  int32_t live;           /* followed now (on, a fresh sample, not a MIDI clock's slave) */
  int32_t peers;
  double tempo;           /* the last sample's session tempo */
  double seq_bpm;         /* the running Seq's tempo (Link's * (1 + nudge)); 0 when nothing plays */
  double nudge;           /* the drift controller's r */
  double err_ms;          /* the last drift measurement (+: Link was ahead) */
  double seq_beat;        /* the Seq's newest booked beat (beats from the play's first step) ... */
  double seq_beat_frame;  /* ... and the HOST frame it sounds at (fractional) */
  double start_frame;     /* the last Link-timed start: the HOST frame of the song's first beat (fractional) ... */
  double start_beat;      /* ... and Link's beat there by the sample in force at the start */
  uint64_t samples, starts, peer_starts, peer_stops, stop_reqs, tempo_follows, drift_steps, req_dropped, play_errors;
} thunder_live_link_status;
/* CONTROL. Follow on / off. Applied at the top of the next quantum; the audio side starts from nothing (no sample, no tempo seen; the drift's learnt rate is kept). E_BUSY: command ring full. */
int thunder_live_link_enable(thunder_live* L, int on);
/* AUDIO (between process calls). One sample of the session. E_ARG (NULL, size < 4, a field past ours not zero, a tempo outside 20 .. 999, a beat / play_beat not finite, a quantum outside 1 .. 16, frame < 0),
   E_STATE (a dead handle). Kept even while follow is off (one copy, no work). */
int thunder_live_link_audio(thunder_live* L, const thunder_live_link_tl* tl);
/* AUDIO (after process). 1: a request for the shell's Link session, *out filled (oldest first; at most 8 wait, a ninth is dropped and counted); 0: none. E_ARG (NULL, size < 4). */
int thunder_live_link_take(thunder_live* L, thunder_live_link_req* out);
/* ANY thread. The relaxed stores of the audio side: each value is valid, the set is not one instant. */
int thunder_live_link_status_get(const thunder_live* L, thunder_live_link_status* out);

/* ---- 9. TEST ONLY ------------------------------------------------------------------------------------------------------------------------------------------ */

/* CONTROL (the consumer of the dump ring). Needs F_DUMP_STEPS (else E_STATE). TEST ONLY, for the browser A/B of docs/port/U37-DESIGN-DRAFT.md section 8: the audio side copies the events of EVERY step it plays
   into a fixed ring (no allocation); this call takes the oldest step and writes it as ONE line of UTF-8 JSON, NUL-terminated, as {"t":<step time>,"bpm0":..,"tks":..,"evs":[{...}, ...]} with EACH EVENT written as tools/seq-golden.mjs compares it (corePlain: keys sorted, numbers rounded to 1e-6;
   native/tests/seq_plain.h is the C++ writer), converted HERE on the control side (it allocates; it is not on the audio path and never runs in a product build).
   Returns the length (> 0), 0 when no step is waiting, or -(needed length) when cap is too small (the step stays). A step the ring could not hold is counted in stats.dump_dropped. */
int thunder_live_dump_step(thunder_live* L, char* json, int cap);

/* ---- OFFLINE RENDER FROM THE LIVE HOST (n1/native-render; THUNDER_LIVE_CAP2_RENDER, caps2 bit 2) ------------------------------------------------------------------------------------------------------------------------
   The app's export (RENDER SONG / RENDER STEMS) on the core: an offline render (render.h, thunder_render_*) of the song the live host last published, with the pads the live host holds, so the page sends nothing again.
   It is NOT the live engine: a render runs on the caller's thread (a shell's worker), never the audio thread, and touches nothing the live host mutates (core/src/render/render_snap.h has the rules).
   ONE EXCEPTION (Fable review, 11 Dec): pump (the pump effects, the master chain) is process-wide state for one thread at a time. A render's pump blocks wait for and hold pump's control gate; the live host's pump
   slots pass their sound dry for the quanta that meet one (stats: the hosts' pumpGated). The file is exact; the live sound is not while a render with effects runs (core/src/fx/fxpump.cpp OFFLINE THREADS).
   thunder_live_render_snap_make   CONTROL (inside the shell's control call). COPIES the sampler pads and their variations (a second copy: up to the pad budget again, not counted in the live budget), keeps the song /
                                   vars texts, kit entries, routes, chop data, SoundFont presets (shared, immutable) and the live-engine voices with their track masks. NULL and *rc: E_ARG (NULL handle),
                                   E_STATE (no song published yet, a dead handle), E_MEMORY. The pads are the control side's CURRENT ones: what is staged and not yet published with pads_publish IS in it
                                   (Fable review, 11 Dec: the text said the opposite; the shells publish right after they stage, so the two are the same there).
   thunder_live_render_snap_opts   ANY. Fills `opts` (zero-filled first, size set) the way a render of the live engine's sound wants: sample_rate = the live host's rate, effects / master_chain / chains / page_timing
                                   from the handle's F_EFFECTS / F_MASTER / F_CHAINS / F_PAGE_TIMING. The caller sets stem, pdc_mode, use_frames, frames, max_frames after it.
   thunder_live_render_snap_render ANY thread, any number at once. thunder_render_create's contract (NULL and `err` on failure, freed with thunder_render_free), its vars from the snapshot (opts->vars_json is ignored).
                                   The handle BORROWS the snapshot's pads and keeps the snapshot alive: free the snapshot whenever you like. A live-engine pad the render cannot build: NULL ("live pad ... refused").
   thunder_live_render_snap_texts  ANY. The song and vars texts the snapshot keeps (views, alive as long as the snapshot; vars may be NULL / 0). 0, or E_ARG (NULL snapshot).
   thunder_live_render_snap_live_masks  The snapshot's OWNER, before any _render of it (never while one is being made). Replaces the live-engine pads' track masks for the renders made after it: masks[p]
                                   as render.h's track_mask (0 all 33 tracks, THUNDER_RENDER_LIVE_NO_TRACKS none, else bits 0 .. 32), n = THUNDER_LIVE_PADS. WHY (Fable review, 11 Dec): the live host's
                                   masks are those of the LAST PLAY (a section / phrase audition narrows them to the played track once stopped: pad_filler.h liveMaskFor), and an export always renders the
                                   whole song, so with the host's masks a bass / voice pad could be silent in the file on every track the audition did not play. The shells' render job gives the song-mode
                                   masks (livePadTracks of the snapshot's song). 0, E_ARG (NULL, n not THUNDER_LIVE_PADS, a bad entry: nothing changed), E_MEMORY.
   thunder_live_render_snap_bytes  ANY. The bytes the snapshot's copies hold.
   thunder_live_render_snap_free   ANY. Drops the caller's reference (NULL allowed). */
typedef struct thunder_live_render_snap thunder_live_render_snap;
thunder_live_render_snap* thunder_live_render_snap_make(thunder_live* L, int* rc);
void thunder_live_render_snap_opts(const thunder_live_render_snap* s, thunder_render_opts* opts);
thunder_render* thunder_live_render_snap_render(const thunder_live_render_snap* s, const thunder_render_opts* opts, char* err, size_t err_cap);
int thunder_live_render_snap_texts(const thunder_live_render_snap* s, const uint8_t** song, size_t* song_bytes, const uint8_t** vars, size_t* vars_bytes);
int thunder_live_render_snap_live_masks(thunder_live_render_snap* s, const uint64_t* masks, int n);
int64_t thunder_live_render_snap_bytes(const thunder_live_render_snap* s);
void thunder_live_render_snap_free(thunder_live_render_snap* s);

#ifdef __cplusplus
}
#endif
#endif
