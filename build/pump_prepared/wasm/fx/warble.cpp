// pump WARBLE in pump.wasm: plugins/warble/PluginWarble.hpp itself, on the DPF stand-in (wasm/shim). See Runner.hpp.
#define PUMP_SHIM_NS pumpshim_warble
#include "PluginWarble.hpp"
#include "Runner.hpp"
PUMP_RUNNER(warble, PluginWarble)
