// The voice JSON of a live-engine pad (bass, vox, acid, mach) to the LivePool's LivePadConfig: ONE parse shared by the offline renderer (thunder_render_set_pad_live) and the live host
// (thunder_live_pad_live), so the two can never read a voice differently. Control thread (allocates while parsing; std::bad_alloc propagates where exceptions are on).
#ifndef THUNDER_RENDER_LIVE_CFG_H
#define THUNDER_RENDER_LIVE_CFG_H
#include <cstddef>
#include <cstdint>

#include "engine/live_pool.h"
#include "thunder/render.h"

namespace thunder {

enum class LiveCfgErr { Ok = 0, Arg, Memory };
// kind: THUNDER_RENDER_LIVE_BASS .. _MACH, _PSYN (step C: a pump synth's live twin, "pmonol" ... "pbreakl"; Arg where pump is not built); params may be null (all tracks). On Ok, *out is filled (trackMask from params). Arg: a bad kind, bad params, JSON that does not parse or names another engine.
LiveCfgErr live_pad_config(int kind, const uint8_t* json, size_t n, const thunder_render_live_params* params, LivePadConfig* out);
// The bytes the nodes of such a pad will hold, judged before they are made (the budget check): per track bass 72000, vox 5 x 66000, acid / mach 53000; a pump synth (psynType, sr) 4 lane nodes a track
// (kLivePsynTrackBytes) and its instances (min(tracks, kPsynInsts) x psyn_live_inst_bytes).
constexpr size_t kLivePsynTrackBytes = 4 * 30000 + 8000;
size_t live_pad_bytes_estimate(int kind, uint64_t trackMask, int psynType = -1, double sr = 48000);

}  // namespace thunder
#endif
