/* As ymfm_inst_opm.cpp, for the OPLL (YM2413) engine, which lives in ymfm_opl.cpp (instantiated by third_party/ymfm/inst_opl.cpp for the OPL family only): this unit has the FM engine template (ymfm_fm.ipp) and
   instantiates it for opll_registers. */
#include "ymfm_opl.h"
#include "ymfm_fm.ipp"
namespace ymfm {
template class fm_engine_base<opll_registers>;
}
