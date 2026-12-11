// pump BOUNCE in pump.wasm: plugins/bounce/PluginBounce.hpp itself, on the DPF stand-in (wasm/shim). See Runner.hpp.
#define PUMP_SHIM_NS pumpshim_bounce
#include "PluginBounce.hpp"
#include "Runner.hpp"
PUMP_RUNNER(bounce, PluginBounce)
