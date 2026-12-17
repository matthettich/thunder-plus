/* ymfm instantiates some chip templates only inside the code that uses them, and inlining can leave no copy to link: this unit includes ymfm_opl.cpp
   (unchanged) and instantiates the OPL / OPL2 / OPL3 register classes and engines explicitly. */
#include "ymfm_opl.cpp"
namespace ymfm {
template class opl_registers_base<1>; template class fm_engine_base<opl_registers_base<1>>;
template class opl_registers_base<2>; template class fm_engine_base<opl_registers_base<2>>;
template class opl_registers_base<3>; template class fm_engine_base<opl_registers_base<3>>;
}
