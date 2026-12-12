// THE LIVE HOST'S RENDER SNAPSHOT (n1/native-render; caps2 bit 2, THUNDER_LIVE_CAP2_RENDER; live.h "OFFLINE RENDER FROM THE LIVE HOST").
//
// WHAT. The app's export (RENDER SONG, RENDER STEMS) on the native core: an offline SongRenderer (render.h, the thunder_render C API) over the song, the vars and the pads the live host holds, so the
// export plays the very pads the live engine plays (the shell's own renders, the page's puts, variations, chop data, SoundFont presets, live-engine voices) without the page sending them again.
//
// THREADS. The snapshot is MADE on the live host's CONTROL thread (LiveHost::renderSnap, inside the shell's LiveEngine::call), and from then on it is IMMUTABLE and owned by nobody but its shared_ptr:
// render_from_snap() may run on ANY thread (the shells' render worker), any number of renders may borrow one snapshot at once (each handle keeps a reference), and the live host never sees it again.
// NOTHING IS SHARED WITH THE LIVE HOST THAT THE LIVE HOST MUTATES:
//   * the sampler pads and their variations are COPIED (memcpy of the PadBuf's samples: the live host frees a replaced pad's PadBuf on its control thread, which a render must never read);
//   * the song and vars TEXTS are the very strings the last thunder_live_song_publish kept (shared_ptr<const std::string>, immutable once made);
//   * kit entries, routes and the chop table are copied by value (RenderPads, SeqChop);
//   * a SoundFont pad keeps the font and its decoded preset through the SAME shared_ptr<const ...> the live host's PadBuf holds (both immutable after the decode; the live host only ever drops its own
//     references). The live host reaps a removed font when use_count() == 1 (LiveHost::reapFonts): a snapshot's reference only delays that (its copies are MADE on the control thread, in renderSnap; off that
//     thread the count only ever falls, so a 1 read there is still exact), and the last drop may then happen on the render thread, never the audio thread (which holds raw pointers only)
//     (shared_ptr's atomic count; the font's destructor frees only what the font owns).
//   * a live-engine pad's voice JSON is copied; every render builds its own nodes from it (thunder_render_set_pad_live), as an offline render does.
// MEMORY. A snapshot holds a second copy of every sampler pad and variation (the live host's budget does not count it); a render borrows them (no third copy) and adds its own mixer, effects and nodes.
#ifndef THUNDER_RENDER_RENDER_SNAP_H
#define THUNDER_RENDER_RENDER_SNAP_H
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "render/render.h"
#include "sf/sf.h"
#include "thunder/render.h"

namespace thunder {

struct LiveRenderSnap {
  std::shared_ptr<const std::string> song, vars;   // the last published song text and vars text (vars may be empty)
  double sr = 48000;                               // the live host's rate (what its pads were rendered for)
  uint32_t flags = 0;                              // the live host's THUNDER_LIVE_F_* (effects, master, chains, page timing: what a render of it should switch on)
  RenderPads meta;                                 // kit, route, chop and the SoundFont pads' SfPad (pointers kept alive by sfFont / sfPcm below); buf / var / st are NOT used
  struct Var { int ii = 0; char kind = 0; int num = 0; int frames = 0; double sr = 0; size_t off = 0; };   // off: into varMem
  struct Pad { std::vector<float> mem; int frames = 0; double rate = 0; bool stereo = false; std::vector<Var> vars; std::vector<float> varMem; };
  std::vector<Pad> pads;                           // kRenderPads entries (frames == 0: no samples)
  std::shared_ptr<const sf::Font> sfFont[kRenderPads];
  std::shared_ptr<const sf::PresetPcm> sfPcm[kRenderPads];
  struct Live { int pad = 0, kind = 0; uint64_t mask = 0; std::vector<uint8_t> json; };
  std::vector<Live> live;                          // the live-engine pads (thunder_live_pad_live's wants), with the track mask the live host gave each
  size_t bytes = 0;                                // what the copies hold (pads + variations + live JSON + texts)
};

// ANY thread. A render handle over the snapshot (thunder_render_create's contract: NULL and `err` on failure; the handle is freed with thunder_render_free). opts as thunder_render_create's, except
// vars_json / vars_bytes, which are the snapshot's (the caller's are ignored). The handle BORROWS the snapshot's pads (it holds a reference: the snapshot outlives every handle made from it).
// liveMasks (may be null): kRenderPads track masks (render.h track_mask rules, already checked) used for the live-engine pads INSTEAD of the snapshot's own (live.h thunder_live_render_snap_live_masks: the
// live host's masks follow its last PLAY; an export wants the whole song's).
thunder_render* render_from_snap(const std::shared_ptr<const LiveRenderSnap>& s, const thunder_render_opts* opts, char* err, size_t errCap, const uint64_t* liveMasks = nullptr);

}  // namespace thunder
#endif
