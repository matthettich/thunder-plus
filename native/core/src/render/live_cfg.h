// The voice JSON of a live-engine pad (bass, vox, acid, mach) to the LivePool's LivePadConfig: ONE parse shared by the offline renderer (thunder_render_set_pad_live) and the live host
// (thunder_live_pad_live), so the two can never read a voice differently. Control thread (allocates while parsing; std::bad_alloc propagates where exceptions are on).
#ifndef THUNDER_RENDER_LIVE_CFG_H
#define THUNDER_RENDER_LIVE_CFG_H
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "engine/live_pool.h"
#include "rt/json.h"
#include "sf/sf.h"
#include "thunder/render.h"

namespace thunder {

enum class LiveCfgErr { Ok = 0, Arg, Memory };
// kind: THUNDER_RENDER_LIVE_BASS .. _MACH, _PSYN (step C: a pump synth's live twin, "pmonol" ... "pbreakl"; Arg where pump is not built), _WAVES (n1/waves-live: "wavesl" with the patch as "waves"; Arg when the patch is missing or refused); params may be null (all tracks). On Ok, *out is filled (trackMask from params). Arg: a bad kind, bad params, JSON that does not parse or names another engine.
LiveCfgErr live_pad_config(int kind, const uint8_t* json, size_t n, const thunder_render_live_params* params, LivePadConfig* out);
// n1/waves-live-edits: the patch part of a kind-6 config: cfg->wavesDoc (W as JSON text), wavesHash, wavesBytes (the probe) and the module list (wavesIds / wavesTypes); Arg: not an object, or refused by the engine. Control thread.
LiveCfgErr live_waves_patch(Json W, LivePadConfig* cfg);
uint64_t live_waves_hash(std::string_view doc);
// n1/waves-live-edits: the patch text with the waves screen's `param` edits written in (the page's wvLiveMod setP: modules[id].params[name] = v; a module not there: nothing; a new name: added last), as JSON text.
// false: `doc` does not parse as an object. Control thread.
struct WavesDocParam { std::string id, name; double v = 0; };
// Reads one edit of the waves screen (thunder_live_waves_edit's `ed`), ONE reader for the live host and the shells' kit text (pad_filler kitWithWavesEdit), so the two copies of the patch can never be edited differently.
// *structural false: a parameter edit, its usable values in *ops (in order; may be empty: no edit). true: the patch after the edit is needed. A `batch` (macros M1) holding only `param` / `params` entries is a parameter
// edit; the first other patch edit in it (or a `lab`, or more than `maxOps` values) makes it structural and *ops is left empty. Entries a batch may not hold are skipped (BATCH_OPS in waves-worklet.js).
// false: not a patch edit, or a `params` / `batch` without a list. Control thread.
bool live_waves_edit_read(Json ed, size_t maxOps, std::vector<WavesDocParam>* ops, bool* structural);
bool live_waves_set_params(std::string_view doc, const std::vector<WavesDocParam>& ops, std::string* out);   // FNV-1a of the patch text (LivePadConfig::wavesHash)
// A kind-6 voice's JSON with its patch ("waves") replaced by `patch` (JSON text): what pad_live would be given for the voice now. false: one of the two does not parse as an object. Control thread.
bool live_voice_set_waves(const uint8_t* voice, size_t n, std::string_view patch, std::vector<uint8_t>* out);
// The bytes the nodes of such a pad will hold, judged before they are made (the budget check): per track bass 72000, vox 5 x 66000, acid / mach 53000; a pump synth (psynType, sr) 4 lane nodes a track
// (kLivePsynTrackBytes) and its instances (min(tracks, kPsynInsts) x psyn_live_inst_bytes).
constexpr size_t kLivePsynTrackBytes = 4 * 30000 + 8000;
size_t live_pad_bytes_estimate(int kind, uint64_t trackMask, int psynType = -1, double sr = 48000, size_t wavesBytes = 0);   // n1/waves-live: wavesBytes = LivePadConfig::wavesBytes (min(tracks, kWavesInsts) runners)

// n1/live-soundfont: the C parameters of a SoundFont pad (thunder_render_sf_params, `size` first; NULL: the defaults trans 0, velo 0.7, atk 1, rel 1, level 0, len 0) to the player's sf::PadParams, with every
// range check of render.h SOUNDFONT PADS (bank 0 .. 16383, prog 0 .. 127, trans +-128, velo 0 .. 1, atk / rel 0 .. 100, level +-200 dB, len 0 .. 3600 s, reserved0 0, a `size` that reaches `trans`). ONE check
// shared by thunder_render_set_pad_sf and thunder_live_pad_sf, so the offline renderer and the live host can never read a pad's numbers differently. false: E_ARG (nothing written). Allocates nothing.
bool sf_pad_params(const thunder_render_sf_params* params, int bank, int prog, sf::PadParams* out);

}  // namespace thunder
#endif
