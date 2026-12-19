# Thunder Plus: Settings and messages audit

Summary
1. Settings are built in code (`gsetSecs`, `buildProj`, `buildScreen`, `projRows`, plus static `#pAudio/#pMidi/#pApp/#pExport/#pMaster/#pSkin` HTML), not run in a browser (the headless run was refused), so grouping is read from code; verify on device.
2. Phone = one gear menu (Audio, Patch, Project, Screen, MIDI, App); desktop splits it into View / Audio & MIDI / Settings; about 100 rows, with the same thing in several places (three "Rate", three "Output", SECT / SECTIONS / SECTIONS BESIDE PHRASE, Keep screen on in two places).
3. Labels mix five styles (ALL-CAPS row names turned into Sentence case by `tsetLabel`, UPPER values, Title case buttons, "(test)", "(old)", internal names such as Page sequencer, Worklets, Runaway kick, Latency comp).
4. About 760 message call sites (564 toast, 90 toastErr, ~55 dialogs, plus 20 in thunder-core-client.js); most are fine. The worst are the native-engine messages ("old engine", "native core", "verdict"), audio-clock messages, and long hex/tick/"sect/phrase/block" jargon in edit toasts. 62 are listed below, ranked by how often they appear.
5. Proposals: a 6-group tree, per-row renames, and a 9-rule message style guide; nothing was changed in the repo. The HANDOVER "Owner's to-do" has no item that lists the Settings duplicates, so the SECT / SECTIONS / SECTIONS BESIDE PHRASE example comes from the brief; I found exactly those three rows (see F1).

---

# Part A. Settings

## A1. How the panels are built

- Gear (`#bSet`, "Settings ▾") opens `#gset`. On **phone/Mobile** (`isMobile()`), one menu shows every section in order: Audio, Patch (only on Waves / Chains screens), Project, Screen, MIDI, (Kit, hidden: it lives in File), App.
- On **desktop** the same panel is three buttons: **View ▾** (Screen + panels + Skin), **Audio & MIDI ▾** (Audio, MIDI), **Settings ▾** (Patch, Project, App). On desktop MIDI and Kit are not in Settings.
- `SET_SHEETS = true`: long lists moved to pop-out sheets: **Screen settings**, **Input settings**, **Record & play settings**, **Song settings**, **Skin**. The menus keep a few "quick" rows plus a button per sheet. Any row not named in `SHEETS` stays loose in its menu (that is where the odd leftovers are).
- Most Project/Screen rows come from `projRows()`, which is also the tracker's PROJECT screen, so labels are the all-caps tracker names, converted to Sentence case by `tsetLabel`. Audio/MIDI/App rows are hand-written HTML with their own style.

## A2. Inventory

Where = group/tab/sheet. P = phone, D = desktop. "Menu" means loose in the menu, not in a sheet.

### Audio (phone: Settings; desktop: Audio & MIDI)

| Label | Where | P vs D | What it does | Default |
|---|---|---|---|---|
| Output | Audio > Output | both | Output device for pads, tracker, previews | System default |
| Show names / Test | Audio > Output | both | Show device names (asks mic permission); beep | n/a |
| Level | Audio > Output | both | Overall output volume after the master | 100 (code default) |
| Output / Input / Rate / Buffer | Audio > Desktop audio device | native desktop only | Native engine device, rates and buffer | Device |
| Copy audio stats | same | native only | Copies timing figures for a bug report | n/a |
| Latency | Audio > Engine | web only (hidden when native) | Lowest / Balanced / Safest buffer | by device |
| Rate | Audio > Engine | web only | Device / 44.1k / 48k | Device |
| Latency comp | Audio > Engine | both | AUTO / ON / OFF: aligns tracks with look-ahead effects | AUTO |
| Live engines | Audio > Engine | hidden unless relevant | Auto / Rendered for pump and waves | Auto |
| Sequencer | Audio > Engine | both | Audio thread / Page (old) / Native core (test) | Audio thread (phone: Page unless chosen; Android native: Native) |
| Worklets | Audio > Engine | test row | On / Off (test) | On |
| Apply (reload) | Audio > Engine | shows after a change | Reloads to apply | n/a |
| Runaway kick (test) | Audio > Engine | phone | Pauses engine if clock runs fast | On |
| Reset audio engine / Copy playback report / Reset audio settings | Audio footer | both | Rebuild engine; copy log; back to defaults | n/a |
| Keep screen on while playing | Audio? No: App > Playing (and PROJECT screen row KEEP SCREEN ON) | both | Screen does not time out | On |
| Background play | App > Playing (and PROJECT row BACKGROUND PLAY) | Android | Keeps playing in background | On |

### MIDI (phone: Settings; desktop: Audio & MIDI)

| Label | Where | What | Default |
|---|---|---|---|
| Connect MIDI | MIDI | Ask the browser for MIDI access | off |
| Engine: Native / Browser | MIDI | Desktop app only | Native |
| Notes in (input + channel) | MIDI > Input | Which input/channel plays notes | Every input |
| Keys play | MIDI > Input | Current instrument or Pads | Current instrument |
| Mapping: Learn / Unlearn / Reset | MIDI > Input | Map pads and knobs | n/a |
| Velocity (checkbox) | MIDI > Input | Off = full velocity | on |
| Ports A-D: device, Delay (ms), Clock | MIDI > Ports | Output cables, gear delay, clock out | None |
| Gear delay: Measure... | MIDI | Measures delay through an audio input | n/a |
| Clock in + from | MIDI | Follow another device's clock | off |
| Ableton Link, Start/stop | MIDI | Desktop app only | off |

### Project (phone: Settings; desktop: Settings)

| Label (as shown) | Group | What | Default |
|---|---|---|---|
| Song & input rows not in a sheet | Project > Song & input | leftovers, e.g. Flx 11-FF (old songs) | n/a |
| Song / Input / Record & play settings (3 buttons) | Project | Open sheets | n/a |
| Input: Input (PAD/KEYS), Play note on entry, Scale mode, Edit step, Sticky keys, Commands, Pattern nav, Follow, Tab, Song mouse, Loop drag | Input sheet | how keys, taps and mouse behave | PAD, on, off, 1 row?, on, device-dependent, on, off, Tracks, on, on |
| Record & play: Resume, Rec timing, Rec velocity, Rec note offs, Metronome, Click level, Count-in, Live transpose | Record & play sheet | playback and recording | off, STEP, on, on, WHILE RECORDING, 60%, 1 BAR, OFF |
| Song: Name, Mono tracks, Poly tracks, Tempo, LPB, Swing, Swing note, Ticks, Scale, Scale root, Pattern len, All phrases to N, Impulse responses | Song sheet | song data | 8, 8, 120, 8, 50%, ... |
| Render & export: Render from, Rate, Bits, Normalize | Project > Render & export (+ Export pad block on Synth page) | render options | row 000, 48K, 24, on |
| Mastering: Limiter, "Open mastering..." | Project > Mastering | master limiter; opens the master window | on |
| Keep screen on / Background play / Update app | tracker PROJECT screen only (App group, skipped in menu) | same as App | |

### Screen / View (phone: Settings > Screen; desktop: View)

| Label | Where | What | Default |
|---|---|---|---|
| Text size, Mixer size | Menu (quick) + Screen sheet | scale | device-dependent |
| Simple phrase | Menu (quick) + Screen sheet | big phrase-only screen | off |
| Follow, Phrase on stop, Arrange on stop | Menu (quick) + Input/Screen | where cursor goes while/after play | OFF, PLAYHEAD, PLAYHEAD |
| Commands, Command bar | Menu (quick) | the two-key command buttons | device-dependent |
| Screen sheet > Text & colour: Step numbers, Screen | | decimal/hex; page colour | decimal, BY SCREEN |
| Layout & panels: Arrange, Arrange side, Side panel, Inst list, **Sect**, Keys keypad, Command bar, Bottom panel, Bottom bar, Perform part, Stage | Screen sheet (desktop: also View > Panels) | which panels show | AUTO, LEFT, shown, hidden, HIDDEN(page off), shown, ..., shown, FX/CLASSIC, off, BY SCREEN |
| Phrase screen: Simple phrase, Neighbors, Pattern view, Arrange focus, Song strip, Playhead offset | Screen sheet | | off, off, on, on, shown, 0 ms |
| Song screen: Classic song, **Sections**, Song peek | Screen sheet | | hidden, on, off |
| Loose in the menu (in no sheet): **Sections beside phrase**, Row color in pattern, Unique per track, Bigger cells on touch, Key hints, Menu help, Pop-up messages, Animations, Pattern text, Fit pattern rows, Low power display, Meter animation quality, Arrange look-ahead | Screen menu "Display" / Project | misc display | off, on, on, off, on, off, on, on, auto, off, off, HIGH, 16 rows |
| Skin | button + Skin sheet | look of app | per skin |

### App, Patch, Master, Export, Kit

| Label | Where | What | Default |
|---|---|---|---|
| Mobile (Thunder); Show chains on Mobile; Show waves on Mobile | App > Layout | Mobile layout and hidden editors | auto by device |
| Keep screen on while playing; Background play | App > Playing | see above | on |
| Check for update; Help & keys; Install app | App > Updates & help | | n/a |
| Storage line; Clear unused samples; Clear unused phrases | App > Storage | | n/a |
| Patch (Waves/Chains only): Quality, Tempo, Show tips, Voices, On-screen keys, MIDI learn, Backups | Patch | | Full, ... |
| Master "Open mastering..." | Project > Mastering | EQ, suppressor, compressor, limiter | n/a |
| Export: Rate, Bits, Level (Normalize / As is), Name (Pad name / + note) | Project > Render & export (Synth page) | pad WAV export | 48k, 24, Normalize, Pad name |
| Kit | hidden; File > Kit | | n/a |

## A3. Findings

**Duplicates and overlaps**
- F1. **Three sect rows with one word:** `SECT` (hide/show the Sect *screen*, default hidden; its checkbox is inverted: "Hide sect page"), `SECTIONS` ("Show section names": the *name lane*), `SECTIONS BESIDE PHRASE` (label "Show SECT in Arrange": that lane in Arrange). "Sect", "section" and "SECT lane" are used for two different things. (Matches the open bug "SECT is showing on the phone although it is turned off": the lane is a different setting from SECT.)
- F2. **Three "Rate":** Audio > Engine Rate (Device/44.1k/48k), Desktop device Rate, Render & export Rate (44.1K/48K, same ones as Export's). Two "Output" and an extra "Level"; "Output" in Audio and "Desktop audio device > Output".
- F3. **Keep screen on / Background play** exist in App, on the PROJECT screen, and Background play is also hinted in a toast.
- F4. **Simple phrase, Follow, Phrase on stop, Arrange on stop, Commands, Command bar** appear in both the quick menu and a sheet. Intended ("quick"), but the owner sees the same label twice.
- F5. **Tempo/LPB/Ticks/Swing** in Song sheet and also in the top bar; Resume and Rec in two places.
- F6. **Limiter** in Mastering (master limiter) vs "Open mastering..." which has its own limiter: two limiters named alike.
- F7. Panel switches (Keypad, Bottom panel, Bottom bar, Perform part, Stage) are in Screen sheet *and* View > Panels on desktop.

**Same thing, two labels**
- F8. Bottom bar: values `FX` / `CLASSIC`; row label "Bottom bar"; its panel is "Bottom panel", "FX bar", "deck". Command bar vs Commands vs "command row" vs "COMMANDS buttons".
- F9. Seq engine: "Page", "Page sequencer", "Page (old)", "old engine", "audio thread", "Audio thread sequencer", "Native core (test)", "native engine".
- F10. Latency: "Latency" (buffer) vs "Latency comp" (plugin delay compensation) vs "Gear delay" vs "Playhead offset".
- F11. "Pattern", "phrase", "block", "sect", "song row": Pattern len, Pattern nav, Pattern view, Pattern text, "All phrases to" all mean phrase length/navigation.

**Belongs elsewhere**
- F12. Mixer size, Playhead offset, Low power display, Meter animation quality, Arrange look-ahead, Bigger cells on touch, Key hints, Menu help, Pop-up messages, Animations are all "display/app" but sit under Screen in different places; only the first two fit Screen.
- F13. Metronome and Click level are on the top strip and in Record & play (fine), but Live transpose is under Record & play (belongs with Input / Playing).
- F14. Scale / Scale root are "Song" but Scale mode is "Input": same feature in two sheets.
- F15. Render & export rows (Rate/Bits/Normalize) are in Project, but Export (pad) Rate/Bits/Level are hidden from the tracker; the same three settings are shared.
- F16. Update / Help live under App; "Mobile (Thunder)" layout switch is in App but is really "device layout".

**Rarely useful, hard to find, test rows**
- F17. Worklets (test), Runaway kick (test), Native core (test), Live engines, Latency comp, Buffer: engineering switches shown to everyone. Group under "Advanced".
- F18. Meter animation quality, Arrange look-ahead, Fit pattern rows, Pattern text: rarely changed; no search except inside sheets.
- F19. Flx 11-FF row appears only in old songs.

**Cryptic wording / abbreviations**
- LPB, TICKS, FLX, CHN, GRV, KEYS/PAD, STAGE ("BY SCREEN / DOGS / OFF"), PLAYHEAD / STAYS, "STEP / TICKS" for Rec timing, Command bar "THIN / BIG", Sequencer "Page (old)", "Pattern nav", "Unique per track", "Neighbors", "Arrange focus", "Song peek", "Song strip", "Runaway kick", "Worklets".

**Inconsistent casing and style**
- Row names are Sentence case (via `tsetLabel`), values ALL CAPS (`WHILE RECORDING`, `BY SCREEN`), Audio values Title case ("Lowest", "Audio thread"), Latency comp values CAPS (`AUTO`), "Show"/"Hide"/"Enable" prefixes on checkboxes (`Show animations`, `Enable low power mode`, `Hide sect page`), button style "Reset audio engine" vs "Clear unused samples" vs "Measure…", mix of `→` and `›` and `▸` in text, mix of "SHOWN/HIDDEN", "ON/OFF", "LEFT/RIGHT".
- Several checkboxes read opposite to what the value says (SECT: checkbox "Hide sect page", value SHOWN/HIDDEN).

## A4. Proposed tree (6 groups, same on phone and desktop; desktop just shows them as 3 buttons)

```
Settings
 1 Sound (was Audio)
     Output: device, volume, test        (merge the 2 "Output" and "Level")
     Format: sample rate, buffer         (one Rate; native/web shown as one row)
     Timing: Latency, Delay compensation
     Advanced (collapsed): Sequencer engine, Live effects, Worklets, Runaway kick
     Fix problems: Reset audio, Copy report, Reset audio settings
 2 MIDI
     Keyboard in, Keys play, Learn
     Outputs A-D (device, delay, clock)
     Sync: Clock in, Ableton Link
 3 Song
     Name, Tempo, Lines per beat, Swing, Scale, Pattern length, Tracks (mono/poly), Impulse responses
     Render and export: render from, rate, bits, level; Master limiter
 4 Editing
     Input mode, Sticky keys, Edit step, Play note on entry, Scale mode, Tab
     Following: Follow, Phrase on stop, Arrange on stop, Resume
     Recording: timing, velocity, note-offs, metronome, count-in, Live transpose
     Mouse: Song mouse, Loop drag, Unique per track
 5 Screen (desktop: View)
     Size: Text size, Mixer size, Bigger cells on touch
     Panels: Arrange (+side), Side panel, Stage, Bottom panel, Bottom bar, Perform, Keypad, Command bar, Inst list
     Song screen: Sect pages, Section names (+ in Arrange)
     Phrase screen: Simple phrase, Pattern view, Neighbors, ...
     Look: Skin, Screen colour, Step numbers, Animations
     Hints: Key hints, Menu help, Messages
 6 App
     Layout (Mobile), Keep screen on, Background play (single copy, Android only)
     Power: Low power display, Meter quality
     Updates, Help, Storage and cleanup
```
Quick rows to keep in the top-level menu: Text size, Follow, Phrase on stop, Arrange on stop, Simple phrase. Add a search box to the main menu (sheets already have one).

## A5. Per-row rename suggestions

| Current | Proposed | Why |
|---|---|---|
| Sect (Hide sect page) | Sect screen: Show | one word per thing; checkbox matches value |
| Sections | Section names | it is the name lane, not the Sect screen |
| Sections beside phrase / Show SECT in Arrange | Section names in Arrange | same |
| Rate (Audio) / Rate (Render) | Audio sample rate / Render sample rate | distinct |
| Output (Desktop audio device) | merge into Output | one row |
| Latency | Audio buffer | it is a buffer size |
| Latency comp | Delay compensation | avoids "Latency" clash |
| Sequencer: Audio thread / Page (old) / Native core (test) | Engine: Recommended / Classic / Native (beta) | no internals |
| Live engines: Auto / Rendered | Pump and waves: Live / Prerendered | says what it does |
| Worklets On/Off (test) | Effects processing (test only) | |
| Runaway kick (test) | Fix fast audio clock (test) | |
| Bottom bar: FX / CLASSIC | Bottom bar: Effects / Classic | |
| Command bar: OFF / THIN / BIG | Command buttons: Off / One line / Big | |
| Commands | merge with Command bar | |
| Stage: BY SCREEN / DOGS / OFF | Side picture: Auto / Dogs / Off | |
| Phrase on stop: PLAYHEAD / STAYS | After stop, cursor: Moves to playhead / Stays | |
| Arrange on stop | After stop, Arrange cursor | |
| Follow: OFF / PATTERN / ON | Follow playhead: Off / Pages / Full | |
| Rec timing: STEP / TICKS | Recorded notes: Snap to step / Keep feel | |
| Rec note offs | Record note releases | |
| Tab: TRACKS / COLUMNS | Tab key moves: Tracks / Columns | |
| Pattern nav | Alt+arrows jump blocks | |
| Unique per track | Copy blocks per track | |
| Song strip | Song row strip (phone) | |
| Neighbors | Show neighbour tracks | |
| Arrange focus | Page into Arrange | already the helper text |
| Song peek | Phrase beside Song | |
| LPB | Lines per beat | spelled out in menu |
| Ticks | Ticks per step | |
| Pattern len | New phrase length | |
| All phrases to 16 | Set every phrase to 16 rows | |
| Low power display | Battery saver display | |
| Meter animation quality | Meter refresh: High / Low / Off | |
| Arrange look-ahead | Arrange page-turn | |
| Mobile (Thunder) | Phone layout | "Thunder" is retired |
| Show chains on Mobile | Show chains editor on phone | |
| Pop-up messages | Messages | |
| Menu help | Show help under settings | |
| Enable low power mode / Show animations / Hide sect page | one pattern: "Show X" or just the noun with On/Off | |
| Keep screen on while playing | Keep screen awake while playing | |
| Background play | Play in background | |

---

# Part B. Messages

## B1. Style guide (proposal)

1. **Say what happened, then what to do**, in 1 sentence, 12 words or fewer; a second sentence only for the action ("Press PLAY to retry").
2. **No internal names** in user text: not "old engine", "native core", "page sequencer", "worklet", "verdict", "S", "chains" as code; put those in the playback report only.
3. **Sentence case**, no trailing colon chains; end full sentences with a period, labels without.
4. **Use curly apostrophes**, one "Couldn't ..." form for failures: "Couldn't save. Reason." Not "could not" / "did not".
5. **One word per thing:** Song, Row, Phrase, Block (Sect = the screen only), Track, Project (song + kit), Kit. Always "project file".
6. **Buttons are verbs naming the result** ("Save project", "Discard changes", "Reload"), not Yes/No; destructive one is last and says what it does.
7. **Hex / ticks / keys only where the user typed them** (an edit toast may show hex; a status toast should not). Show shortcut only once per session.
8. **Tone:** calm, no blame, no "!", no jokes; do not say "test", "beta" unless it is a setting.
9. **Length by severity:** info toasts 2 s; warnings 4 s with the action; errors stay until dismissed or 6 s. Failures always use `toastErr`.

## B2. Ranked messages

Ranked by how often the owner sees them (play/stop/save/undo first, then edit toasts, then rare audio and engine messages). "L" = line in `index.html` unless "client" = `thunder-core-client.js`.

| # | Current text | When (L) | Problem | Proposed |
|---|---|---|---|---|
| 1 | `Nothing to undo` / `Nothing to redo` | Undo/Redo with empty stack (22578) | fine; only inconsistent with `Undo: kit X` | keep; make "Undo: kit X" -> "Undid kit change" |
| 2 | `Undo: pad 07 Kick` / `Undo: waves patch` | undo/redo (22585-22618) | label looks like a button | `Undid: pad 07 Kick` |
| 3 | `Saved <name>` / `Saved <name> to Downloads` | Save (15436-15481, 27090-27105) | fine; Downloads one fine | keep |
| 4 | `Couldn’t save: unknown error` | save fails (15435) | "unknown error" tells nothing | `Couldn’t save. Try Save as, or check storage.` |
| 5 | `Couldn’t save to <file>: <err>. Choose where to save it.` / `... Still unsaved.` | 27091, 27096 | two endings, raw error | `Couldn’t save <file>. Your changes are still unsaved. Use Save as.` |
| 6 | `Couldn’t save there (<err>). Saved to Downloads instead.` | 27107 | raw error | `Couldn’t save there, so it went to Downloads.` |
| 7 | `Couldn’t save the project (storage full), so no reload. Save it to a file first (File ▾ › Save).` | 24767 | long; two arrows styles | `Storage is full, so the app didn’t reload. Use File > Save first.` |
| 8 | `Storage full: kit saved without its samples. Export a kit or project file to keep them.` | 15313 | long | `Storage full. Kit saved without samples. Export a project file.` |
| 9 | `Restore unsaved changes?` + `The app was closed with unsaved changes to “X” (when). Restore them? Discard throws them away.` [Restore] [Discard] | native shell start (25424) | "Discard throws them away" is explanation of a button; title repeats | Title `Recover unsaved work?`; body `“X” was closed with unsaved changes (time).`; buttons `Recover` / `Discard changes` |
| 10 | `Save changes to “X”?` / `The project has changes that aren’t saved in a file yet (file). Save the project before <what>? If you don’t, a backup is kept (File ▾ → Restore a backup…).` [Save project] [Don’t save] | okToLeave (27049) | 3 sentences, dialog asks twice | `Save changes to “X”?` body `Otherwise a backup is kept (File > Restore a backup).` buttons `Save` / `Don’t save` |
| 11 | `You have unsaved samples` / `Samples you recorded or loaded aren’t saved in a project file yet. Save the project…` | 27049 | says "samples" for a project | `Save “X” before you go?` body `New samples are only in this browser.` |
| 12 | `Playing with the old engine: <why>` | first PLAY of each song on native (client 293) | "old engine" is jargon; `<why>` is raw reason ("no-verdict") | `Playing in compatibility mode. <short reason>` (or just `Using the standard audio engine for this song.`) |
| 13 | `The native engine stopped: <why>. Press PLAY: the old engine plays this song.` | engine died (client 405) | two internal names | `Audio engine stopped (<reason>). Press PLAY to continue.` |
| 14 | `the engine stopped answering` (why) | beat watchdog (client 397) | passes into #13 | `it stopped responding` |
| 15 | `The native engine is restarting: the song stopped.` | client 435 | | `Audio engine restarting. Press PLAY in a moment.` |
| 16 | `Native engine: <reason>. The song keeps playing as it was before this edit.` | refused edit (client 354) | "reason" raw; unclear | `That change can’t play live. The song keeps playing as before.` |
| 17 | `the native engine did not answer` / `the kit has not reached the native engine yet` / `the native engine cannot play this song` | reason texts (client 286-287) | engine words | `the audio engine didn’t respond` / `the kit is still loading` / `this song needs the standard engine` |
| 18 | `Pads are too big for the native engine: playing with the old engine` | client 541 | | `Some pads are too big for this engine. Using the standard engine.` |
| 19 | `Native engine: <w; w>` | warnings once per song (client 298) | prefix + raw list | `Heads up: <plain warning>` |
| 20 | `Resume plays from the start of the row on the native engine.` | first resume (client 113) | | `Resume restarts the current row.` |
| 21 | `The audio is back: playing from row N.` | audio returns (client 156) | fine | keep |
| 22 | `Stopped: <headphones were unplugged / another app took the audio / ...>.` | client 453 | fine | keep; "the audio output changed" -> "audio output changed" |
| 23 | `The audio clock went out of step, so the song moved to the Page sequencer. The audio thread sequencer comes back once the clock has been steady for a while.` / `... PLAY uses the Page sequencer until you reload the app.` | 26127 | engine names x3, very long | `Audio timing slipped, so playback switched to safe mode. It will switch back by itself.` / `... Reload the app to switch back.` |
| 24 | `The audio thread fell behind, so ...` | 26127 | same | `The device couldn’t keep up, so ...` |
| 25 | `Audio-thread sequencer didn’t load: playback uses the Page sequencer` | 25864 | | `Using safe playback mode (fast mode didn’t load).` |
| 26 | `Audio-thread sequencer is out of date: reload to use it (playback uses the Page sequencer until then)` | 26177 | | `A newer audio engine is ready. Reload the app to use it.` |
| 27 | `Playback stopped: <message>.` / `Audio was interrupted: press PLAY to continue.` | 25709, 25604 | raw message | keep second; first: `Playback stopped. <reason>` |
| 28 | `Sequencer: audio thread, from the next PLAY.` / `Sequencer: native core (test), from the next start.` / `Sequencer: page, from the next PLAY.` | Settings change (16143) | start vs PLAY, jargon | `Engine changed. It applies from the next PLAY.` |
| 29 | `Native engine reset: the song is sent to it again.` / `Audio engine reset: every note and effect cleared.` / `Audio hasn’t started yet: nothing to reset.` | 24689-24707 | | `Audio reset. Press PLAY to resume.` / `Nothing to reset yet.` |
| 30 | `Reload the app?` + `<msg> Reset audio engine can’t fix this. Your project is saved first and comes back after the reload.` | 24745 | long; internal | title `Reload to fix audio?` body `A reset can’t fix this. Your project is saved first.` buttons `Reload` / `Not now` |
| 31 | `Background play is off: playback breaks up when the screen is off or the app is in the background.` [Turn on] | 26503 | fine; long | `Background play is off, so audio may break up with the screen off.` |
| 32 | `Background play off: playback breaks up with the screen off. Testing only` | 26490 | duplicate of 31 | reuse 31 |
| 33 | `pump and waves live use pre-rendered sound for now: <why>. Settings → Audio → Live engines → Auto retries live` | 25129 | very internal | `Some effects are using pre-rendered sound (<why>). Settings > Sound > Advanced retries live.` |
| 34 | `An effect couldn’t start: its track plays without it. Reload to restore it` | 22040 | fine; add punctuation | `An effect didn’t start, so its track plays without it. Reload to restore it.` |
| 35 | `<Effect> stopped and is bypassed. Change its settings to restart it.` | 22035 | "bypassed" jargon | `<Effect> stopped. Change a setting to restart it.` |
| 36 | `Worklets are off (Settings › Audio): track effects and chains are silent` | 24836 | "Worklets" | `Effects are turned off (Settings > Sound > Advanced), so tracks play dry.` |
| 37 | `A …pump synth stopped working and is silent until the page is reloaded.` | 23832 | name + "page" | `A synth stopped working. Reload the app to restore it.` |
| 38 | `Effects couldn’t load in this view. They work in the installed app.` / `Effects are still loading.` | 14613 | "this view" | `Effects can’t run here. Use the installed app.` |
| 39 | `Can’t save files in this view` | 15474 | "view" | `This version can’t save files.` |
| 40 | `Row 000 is empty. Put a sect on it, or move to a row that has some.` / `Nothing to play here yet.` | PLAY with nothing (25481) | "some" what; "sect" | `Nothing on this row. Add a block or move down.` / `Nothing to play yet.` |
| 41 | `Nothing to render: row 000 is empty. Set RENDER FROM to the song’s first row` | 26795, 27478 | caps setting name | `Nothing to render from row 000. Change Render from in Settings.` |
| 42 | `Render canceled: nothing was saved.` / `Render failed: <err>` / `Already rendering…` | 26852, 26787 | raw err | `Render stopped. Nothing saved.` / `Render failed. <short reason>` / `Already rendering.` |
| 43 | `Render is silent: check for muted tracks or empty instruments` | 26938 | fine | keep |
| 44 | `Take is silent: check the input is picked and turned up` | 17054 | "Take" jargon | `Recording is silent. Check the input and its level.` |
| 45 | `The take is empty.` / `Nothing was recorded.` / `The sample is too short to use.` | 17176, 17052, 17192 | three phrasings | `Nothing was recorded.` for both first two |
| 46 | `Audio input lost (<why>): the take so far is kept` | 19018, 19088 | | `Input lost. What you recorded so far is kept.` |
| 47 | `Input fell behind: that part of the take is silent` | 19009 | | `Input couldn’t keep up. Part of the recording is silent.` |
| 48 | `Opening <dev>… if macOS asks for the microphone, allow it.` | 16062, 18994, 19067 | OK; repeated | keep, show once |
| 49 | `Allow microphone access to see device names. Until then, devices stay numbered.` | 16015 | ok | `Allow the microphone to see device names.` |
| 50 | `The audio output “X” is gone: playing on the system default.` / `... was unplugged: playing through the system default.` | 25686, 16092 | two forms | `“X” was unplugged. Using the system default.` |
| 51 | `Couldn’t read that audio file` / `Couldn’t read that file as audio` / `Couldn’t read that file as a SoundFont` | many (14076, 14228, 14271, 16455, 17503, 27692) | 3 wordings of one error | `Couldn’t read that audio file.` everywhere |
| 52 | `Couldn’t read that kit file` / `Couldn’t read that chains file.` / `Couldn’t read that project file.` / `... presets file` | 16377, 19442, 27135, 12536 | punctuation varies; shows raw `err.message` | `Couldn’t open that <kit/project/chains> file.` |
| 53 | `<file> isn’t a project, kit, preset or chains file.` / `Can’t use <file> here. Drop audio, a .thunder project, a kit or a .mid file.` | 17800, 17802 | | `Can’t open <file>. Drop audio, .thunder, a kit or .mid.` |
| 54 | `Saved by a newer Thunder Plus: some things may not play right. Update the app` | 27121 | | `This project is from a newer version. Update the app to play it correctly.` |
| 55 | `Thunder Plus <n> is out. Press Update at the top to get it.` | 15820 | fine | keep |
| 56 | `Thunder Plus is open in another tab: the last tab to save wins, so use one` | 22646 | fine | `Open in another tab. The last tab to save wins; keep one open.` |
| 57 | `No saved song was found in this browser, but N backups are here: File › Restore a backup… brings ...` | 22512 | long | `No saved song found. N backups exist: File > Restore a backup.` |
| 58 | `Backups are failing. Export a project file to keep your work (File → Save).` | 27369 | fine | `Backups aren’t saving. Use File > Save now.` |
| 59 | `Restored the backup of X from 5 min ago. Save it to keep it in a file` | 27383 | | `Restored X (5 min ago). Save to keep it.` |
| 60 | `Sample too big to store: RECENT keeps it only until the app closes.` | 16702 | caps | `Sample too big to store. Recent keeps it until you close the app.` |
| 61 | `Google Drive isn’t set up yet (needs a client ID: see docs/GOOGLE-DRIVE-SETUP.md).` | 27239 | file path shown to user | `Google Drive isn’t set up in this build.` (path to log) |
| 62 | `Saved X to Drive (fn) as a new copy (the old one is read-only to this app).` | 27265 | | `Saved a new copy of X on Drive. The old one can’t be changed by this app.` |
| 63 | `Kit is locked: free up N slot(s) first (kit slot per track is on in Settings → Kit)` / `SLOTS is locked: a kit slot per track is on (Settings → Kit)` | 14290, 9638 | wordy | `Slots are locked while “slot per track” is on. Turn it off in Kit settings.` |
| 64 | `No free phrases left` / `No free sects left` / `No room: needs six free sects and up to sixteen free phrases.` | 22831, 22846, 11110 | "sect" and "phrases" limits unclear | `Out of free phrase numbers. Use Settings > Song > Clear unused phrases.` |
| 65 | `Make unique works on the SONG screen.` / `CLONE works on the SONG screen.` / `Insert paste works on the Song screen and Arrange.` / `INS works on the Song, Sect and Phrase screens.` | 29674-29868 | inconsistent caps; button names in caps | `Open the Song screen to <make unique / clone / insert>.` |
| 66 | `Clone copied (n blocks) · ⌘V pastes a unique copy`, `Cut n blocks (phrases kept) · ⌘V pastes them` | 29691-29702 | middle dots chains | `Copied n blocks. Paste with ⌘V.` |
| 67 | `Pattern 0A has notes · a bus track takes commands only` | 28354 | | `A bus track only takes FX commands.` |
| 68 | `Phrase 0A also plays on track 3: edits here change those too. UNIQ on this block gives this track its own copy.` | 28412 | "UNIQ" | `Phrase 0A is shared with track 3, so edits change both. Make it unique to separate them.` |
| 69 | `Timing: LPB 8, 6 ticks a step, 120 BPM. Playback is unchanged.` | 22254 | | `Song timing kept: 120 BPM, 8 lines per beat.` |
| 70 | `Each sidechain has its own Source now. N tracks that fed the sidechain bus now listen to track NN. Change Source to pick another.` | 22258 | long | `Sidechains now have their own source (track NN). Change it on the effect.` |
| 71 | `Animations are off. Settings → ANIMATIONS turns them back on.` / `Side panel hidden. Settings → SIDE PANEL brings it back.` | 16261, 28254 | caps UI name | `Animations off. Turn them on in Settings > Screen.` |
| 72 | `Hid N tracks. Nothing is deleted: ... brings them back.` | 28223 | | `Hid track N. Nothing is deleted.` |
| 73 | `Panic: every note let go (and All Notes Off on 2 MIDI ports).` | 26241 | | `All notes stopped.` |
| 74 | `Lines/beat` info: `LPB: lines per beat...` label | n/a | | see renames |
| 75 | `Pick a MIDI device for a port first (Settings › MIDI › Ports).` | 17111 | fine | keep |
| 76 | `The desktop app’s MIDI connection stopped. Reconnecting.` | 18860 | fine | keep |
| 77 | `Touch a slider first, then turn the knob.` / `X now follows CC 21. Learn another, or tap Done.` | 17887, 17884 | fine | keep |

Dialog button labels to unify: `Replace` / `Clear` / `Save project` / `Don’t save` / `Restore` / `Discard` -> `Save` / `Don’t save`, `Replace`, `Clear`, `Recover` / `Discard changes`, `Reload` / `Not now`.

## B3. Where the confusing native-engine wording lives

- `thunder-core-client.js` lines 286-298 (reason texts and `fallbackNote` / `warnNote`), 113, 354, 405, 435, 541: all user-visible text there contains "native engine" or "old engine". Fix once in `reasonText`/`TEXT` plus the six `host.toast(...)` calls; keep the technical strings in `pbLog` (playback report) only.
- Open question from HANDOVER (#4): the 2.5 s "engine stopped" wait and "a refused edit keeps playing" are tied to #13 and #16.

## B4. Suggested order of work (when stable)
1. Native-engine and audio-clock messages (#12-#33): few places, high confusion.
2. Save / restore / unsaved dialogs (#4-#11): most visible.
3. Settings renames in A5 plus the SECT / SECTIONS fix (F1).
4. The "Couldn't read that X file" family (#51-#53): one helper.
5. Edit toasts in the tracker (#40-#70).
