// The chip layers (web builds 846-851): nkopl (OPL3, Nuked), nkopn2 (OPN2, Nuked), nkopm (OPM / OPP, Nuked) and ymopl / ymopll / ymopn / ymopm (the ymfm chips OPL OPL2 OPL3 / OPLL / OPN OPNA OPNB OPN2 OPN2C / OPM OPZ).
// index.html's nkOsc / nkoOsc / nkmOsc / ymOsc with nkRegs / nkoRegs / nkmRegs / ymoRegs / ymlRegs / ymnRegs / ymmRegs (the layer's fields become the chip's registers), nkPitch / nkoPitch / nkmPitch / ymFnum / ymnPitch
// (the note becomes the chip's frequency registers), nkStream (64-frame chunks, key-off at the pad's gate, AC coupling) and the shared resampler (dsp/chip-common/chip_resample.h with its kernel nkKernel), line for line:
// every Number a double in the JS's order of operations, Math.* as js_*, the float32 values the wasm computes in float. The chips are the unchanged upstream sources (third_party/nuked-*, third_party/ymfm).
// One ChipLayer per layer, made on the control side (it allocates: the chip, a kernel table shared by (output rate, chip rate)); s() / blk() allocate nothing.
#ifndef THUNDER_ENGINE_LAYER_CHIPS_H
#define THUNDER_ENGINE_LAYER_CHIPS_H
#include "engine/engine.h"

namespace thunder {
struct ChipLayer;
bool chip_is(LType t);                                              // nkopl nkopn2 nkopm ymopl ymopll ymopn ymopm
LType chip_layer_type(const char* name, size_t n);                  // the JS name -> LType (Other if it is not a chip layer)
ChipLayer* chip_layer_new(const EngLayer& L, double sr, double gate);   // nullptr: out of memory (the layer is then silent)
void chip_layer_free(ChipLayer* c);
void chip_layer_blk(ChipLayer* c, double inc);                      // osc.blk(t, env, inc): fHz = inc * sr
double chip_layer_s(ChipLayer* c);                                  // osc.s()
}  // namespace thunder
#endif
