/* As third_party/ymfm/inst_opl.cpp (the web build's own instantiation unit), for ymfm_opm.cpp: the OPM engine's FM clock / output are used by this port's wrapper directly (src/engine/chip_ymfm.cpp), and an optimising compiler can
   leave no out-of-line copy of them in ymfm_opm.cpp (the wasm link keeps whatever the one clang build emits). This unit includes ymfm_opm.cpp (unchanged) and instantiates the register class and engine explicitly. */
#include "ymfm_opm.cpp"
namespace ymfm {
template class fm_engine_base<opm_registers>;
}
