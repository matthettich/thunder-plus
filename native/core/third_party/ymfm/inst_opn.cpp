/* as inst_opl.cpp, for ymfm_opn.cpp: the OPN and OPNA register classes and engines (OPNA is also OPNB / OPN2) */
#include "ymfm_opn.cpp"
namespace ymfm {
template class opn_registers_base<false>; template class fm_engine_base<opn_registers_base<false>>;
template class opn_registers_base<true>; template class fm_engine_base<opn_registers_base<true>>;
}
