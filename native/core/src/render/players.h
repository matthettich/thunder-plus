// THE PLAYERS (N1, LIVE-ROUTE step 0): the note players of a song render behind one class. Dispatch of a note-class event (note / off / mod / stp) to the
// player its pad is routed to, the pools (the sampler's VoicePool, the SoundFont pool), the track's voice list they share (the poly cap of four by serial,
// the takeover, the choke), the routing stats and the voice count. This is core/core-processor.js ThunderCore.ev() for the events that start, move or
// stop voices; SongRenderer keeps what is not a player's: the mixer's events, the beat clock, the effects, the sequencer and the quantum loop.
// A move of code only: every render is bit-identical to the one before. Live engines (LivePool) join here later.
//
// REAL-TIME RULES: the constructor allocates; dispatch() / render() allocate nothing and take no lock.
#ifndef THUNDER_RENDER_PLAYERS_H
#define THUNDER_RENDER_PLAYERS_H
#include <atomic>
#include <cstdint>

#include "engine/live_pool.h"
#include "render/render.h"
#include "rt/spsc.h"

namespace thunder {

// STRETCH (n1/live-stretch): the audio thread's request for a stretched buffer no snapshot has yet (pad + key); the live host's control thread pops it in collect(), renders the
// buffer (render/stretch.h) and publishes it with the pads. A small POD: the ring copies it.
struct StretchAsk { int pad = -1; StKey key; };
typedef Spsc<StretchAsk, 64> StretchAskRing;

// The note-routing counters (RenderStats's fields of the same names are copied from here).
struct PlayerStats {
  int notes = 0, notesPlayed = 0, notesNoPad = 0, notesMidiOnly = 0, notesShapedRev = 0;
  int notesLive = 0, notesSf = 0, notesSfPlayed = 0, notesVar = 0, notesVarMissing = 0, notesUnshaped = 0, notesStretched = 0;
  int notesLivePlayed = 0;                              // notes of a live pad a node sounded (a subset of notesLive)
  int notesStretchExact = 0, notesStretchStale = 0;     // STRETCH: notes of a sync 2 / 3 instrument that played their own stretched buffer / the nearest one of the same kind (RenderPads::nearStretch)
  uint32_t stretchAskDropped = 0;                       // STRETCH: requests for a missing stretched buffer the ring had no room for (the next note of that key asks again)
  int notesLate = 0;                                    // setDropLate: notes dropped for lateness (counted in `notes`, in no route's counter)
  int peakAll = 0;   // the most voices of all pools sounding together (sampled after every event: samplePeak())
};

class Players {
 public:
  // Control thread. Neither the Song nor the pads are held by reference (a live host adopts a new Song snapshot while playing and the old one is freed: P1):
  // dispatch() takes the Song it should read, and the pads are read through a pointer the owner may re-point between quanta (setPads). The pads must outlive their use.
  Players(const RenderPads* pads, double sampleRate, int maxVoices);
  void setPads(const RenderPads* pads) { pads_ = pads; }
  // LATENESS (B7, U36 PR B). Off by default: every render is bit-identical to before. On (the live host turns it on): a NOTE whose time is more than kNoteLateSec (0.15 s, midisched.h seq_note_late) behind the
  // quantum's start t0 (setTime) is not played, by any route (sampler, SoundFont, live engine), and counts in stats().notesLate. A late MONO note (not e.poly) still lets go of the track's previous voices and its
  // choke group (MidiSched's rule); a late poly note touches nothing. Off / mod / stp and every other event are never dropped for lateness.
  // THIS IS NOT THE WEB'S RULE, ON PURPOSE. The web's own core PLAYS a late sampler, SoundFont or live-engine note at once (core-processor.js: sampler startNote at max(ev.t, currentTime) :591, SoundFont :447, live
  // liveNote :694); index.html coreMsg drops `e.t < currentTime - 0.15` (:25325) only for notes the core did not play, because `if (e.core) continue` (:25315) comes first. And the web's gear path (moEv :18153, before
  // that test) sends a late OUTPUT 2 note. Natively ONE rule covers pad and gear (the lead's ruling, U36-SPEC 2.5): after a stall or a seek of more than 0.15 s the pad and the gear agree and there is no burst of
  // late hits; the web plays them in a burst. Audible difference: only when the sequencer lags the audio clock by more than 0.15 s. A late mono note ends the previous voice in both. A MIDI-only instrument
  // (OUTPUT 1) sounds no pad and is not counted here, as before.
  void setDropLate(bool on) { dropLate_.store(on, std::memory_order_relaxed); }

  // A note, off, mod or stp event (any other type: returns false, nothing done). `seq` gives the arp table and the bpm the voices read.
  bool dispatch(const SeqEvent& e, const Seq& seq, const Song& song);
  // HAND-PLAYED NOTES (n1/note-on). handNote: a SEV_NOTE that no sequencer made (a key or a pad played by hand), through the very same note() as a song's note (same routes, same mono takeover of the track's voices
  // and choke group, same polyphony cap, same lateness rule); no Seq is needed (no arpeggio table, the tempo is given). handOff: a SEV_OFF (track, optional SH_COLS mask). Audio thread, allocation-free.
  bool handNote(const SeqEvent& e, double bpm, const Song& song);
  void handOff(const SeqEvent& e);
  // RESET TRACK (web #251: the core's message {op:'stp', track, t}): this track's voices in BOTH pools let go as STOP lets them go (a voice booked to start later never sounds). Not the sequencer's STP
  // command (that is dispatch(SEV_STP), stop = false). Control / audio thread between blocks, as dispatch(); allocation-free. The pump NOTES FROM routing (the page's pmNotes) has no native counterpart yet.
  void stopTrack(int track, double t) { pool_.stopTrack(track, t); sfpool_.stopTrack(track, t); live_->stopTrack(track, t); if (tail_) tail_->stopTrack(track, t); }
  // TRACKS MOVED (web 884): sampler and SoundFont voices go to their track's new number. The live engines' nodes are built per track and cannot move: what they hold on a moved number is let go.
  void moveTracks(const int* from, double t) { pool_.moveTracks(from); sfpool_.moveTracks(from); for (int k = 0; k < kVoiceTracks; k++) if (from[k] != k) { live_->stopTrack(k, t); if (tail_) tail_->stopTrack(k, t); } }
  // The quantum's clocks, then its voices added into the mixer's per-track inputs.
  void setTime(double t0, int64_t frame0);
  void render(float* const* inL, float* const* inR, int frames, double t0, int64_t frame0);

  void stopAll(double at);                               // every voice of every pool lets go at `at` (for a live host)
  int voices() const { return pool_.active() + sfpool_.active() + live_->active() + (tail_ ? tail_->active() : 0); }   // voices still sounding (the sampler's, the SoundFont pool's, the live engines': C4)
  // U37 P1: the epoch each voice slot's live or booked voice started on, both pools (the live engines hold no pad data: a node owns its parameters). out: epochSlots() entries, zeroed by the caller; the sampler pool's
  // slots first, then the SoundFont pool's. 0 = no voice or an untracked one. Audio thread, allocation-free.
  int epochSlots() const { return pool_.capacity() + sfpool_.capacity() + (extra_ ? extra_->capacity() : 0) + (extraSf_ ? extraSf_->capacity() : 0); }
  void epochVoices(uint64_t* out) const { pool_.epochVoices(out); sfpool_.epochVoices(out + pool_.capacity()); if (extra_) extra_->epochVoices(out + pool_.capacity() + sfpool_.capacity());
    if (extraSf_) extraSf_->epochVoices(out + pool_.capacity() + sfpool_.capacity() + (extra_ ? extra_->capacity() : 0)); }
  // N1 (dry notes): another pool whose voices read these pads (the live host's DryBus). Only its EPOCHS are reported here, so a pad's buffer is not freed under one of its voices; its notes, its voices and its sound
  // are none of the Players' business. Control thread, before PadsHost::create (the board is sized there); the pool must outlive the Players' use.
  void setExtraPool(const VoicePool* p, const sf::SfPool* sf = nullptr) { extra_ = p; extraSf_ = sf; }   // N5: and its SoundFont voices
  const RenderPads* pads() const { return pads_; }       // the pads adopted now (audio thread)
  void songOver(double at) { live_->releaseHeld(at); if (tail_) tail_->releaseHeld(at); }    // C4: the sequencer has ended: live voices still held let go at `at`
  void samplePeak() { const int v = voices(); if (v > st_.peakAll) st_.peakAll = v; }
  const PlayerStats& stats() const { return st_; }
  VoicePool& pool() { return pool_; }
  const VoicePool& pool() const { return pool_; }
  sf::SfPool& sfPool() { return sfpool_; }
  const sf::SfPool& sfPool() const { return sfpool_; }
  LivePool& live() { return *live_; }                    // the live engines' pool (declare a pad with live().addPad before the first block)
  const LivePool& live() const { return *live_; }
  // LIVE ENGINES IN THE LIVE HOST (n1/live-engines-host). adoptLive(p): the players use pool `p` from now on (nullptr: back to their own, empty-of-pads pool) and the pool they used is returned (nullptr when it was
  // their own): the caller owns it and frees it on the CONTROL thread. Audio thread, between quanta, only while no live voice of the old pool sounds (the live host checks active() == 0 and IDLE). Allocation-free.
  LivePool* adoptLive(LivePool* p) { LivePool* o = live_; live_ = p ? p : &liveOwn_; live_->tailFadeClear(); return o == &liveOwn_ ? nullptr : o; }
  // n1/live-swap (CAP_LIVE_SWAP). swapLive(p): a live pool offered DURING a play (audio thread, between quanta, allocation-free). The new pool inherits the old one's clock and engine-target state (LivePool::inheritState).
  // If the old pool has no voice sounding (nor one the 4 s limit ended that is still heard: such a pool is a tail for its 20 ms fade) it is simply replaced and returned in *retired (nullptr when it was the players' own) for the control thread to free. Otherwise it becomes the TAIL: it keeps rendering
  // and gets off / mod / stp / tempo / eng / stop, and every note of a pad it has taken over still reaches it only as a takeover (a new note on its track lets its voices go, as the JS's one voice list does), so a
  // sounding note keeps the OLD parameters until it is released and every new note plays the new pool. Refused (false, nothing done) while a tail still sounds: the offer waits.
  // retireTail(&r): once the tail is silent (a voice the 4 s limit ended while still audible is faded out first: LivePool::tailEnded) it is dropped and returned in *r (nullptr if it was the players' own); true when one was dropped. liveSounding(): voices of both live pools (the host's "silent" test).
  bool swapLive(LivePool* p, LivePool** retired) {
    if (tail_ || !p) return false;
    p->inheritState(*live_);
    LivePool* o = live_; live_ = p; p->tailFadeClear();
    if (o->active() == 0 && o->tailEnded()) { *retired = (o == &liveOwn_) ? nullptr : o; return true; }
    tail_ = o; *retired = nullptr; return true;
  }
  bool retireTail(LivePool** r) { if (!tail_ || tail_->active() != 0 || !tail_->tailEnded()) return false; *r = tail_ == &liveOwn_ ? nullptr : tail_; tail_ = nullptr; return true; }
  bool hasTail() const { return tail_ != nullptr; }
  void releaseTailHeld(double at) { if (tail_) tail_->releaseHeld(at); }   // F2: the tail's held voices let go (their release), nothing cut
  LivePool* takeTailForce() { LivePool* t = tail_; tail_ = nullptr; if (t) t->tailFadeClear(); return t == &liveOwn_ ? nullptr : t; }   // the destructor's path (no audio thread)
  int liveSounding() const { return live_->active() + (tail_ ? tail_->active() : 0); }
  // Fable review 14 Dec (F4): a …waves structural edit's crossfade on EITHER pool. The old runners belong to the edit's message; a lead of the pool that became the tail still reads them until its fade ends.
  bool wavesFading(int pad) const { return live_->wavesFading(pad) || (tail_ && tail_->wavesFading(pad)); }
  void seqGo(bool on, double at) { live_->seqGo(on, at); if (tail_) tail_->seqGo(on, at); }
  // setLiveOverridesRoute(true) (the live host only): a pad the live pool has plays its live engine whatever its route in the pads snapshot (the shells keep the rendered twin in the pad as the sampler
  // route's sound, so a pad that has no node still plays). Off by default: a render keeps ruling D8 (only PadRoute::Live reaches the pool), bit-identical to before.
  void setLiveOverridesRoute(bool on) { liveOverride_ = on; }
  // STRETCH: where a note whose stretched buffer is missing asks for it (the live host's ring; null, the default: nobody to ask, as in an offline render, which prepares every
  // buffer it can foresee before its first block). Control thread, before the first block; the ring must outlive the Players. The audio side only pushes (wait-free; a full ring drops
  // the ask, counted in stats().stretchAskDropped).
  void setStretchAsk(StretchAskRing* r) { stAsk_ = r; }

 private:
  void note(const SeqEvent& e, const double* arp, double bpm, const Song& song);
  void capPoly(const SeqEvent& e);                       // a poly note: the track's cap of four is shared by both pools, oldest first (core-processor.js :442-443, :582-583: one list)
  void takeAll(const SeqEvent& e, int pad);              // a note the sampler does not play: the track's voices in BOTH pools give way (one voice list in the JS)
  const RenderPads* pads_;
  VoicePool pool_;
  sf::SfPool sfpool_;
  LivePool liveOwn_;
  LivePool* live_ = &liveOwn_;                           // adoptLive
  LivePool* tail_ = nullptr;                             // swapLive: the replaced pool while its voices still sound
  void liveTake(const SeqEvent& e, int ck) { live_->take(e, ck); if (tail_) tail_->take(e, ck); }
  bool liveOverride_ = false;                            // setLiveOverridesRoute
  PlayerStats st_;
  std::atomic<bool> dropLate_{false}; double t0_ = 0;                // setDropLate; the quantum's start (setTime)
  uint64_t serial_ = 0;                                  // voice serials (age across the pools)
  StretchAskRing* stAsk_ = nullptr;                      // setStretchAsk
  const sf::SfPool* extraSf_ = nullptr;                  // setExtraPool
  const VoicePool* extra_ = nullptr;                     // setExtraPool
};

}  // namespace thunder
#endif
