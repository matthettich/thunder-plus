#include "PluginCatch.hpp"

START_NAMESPACE_DISTRHO

Plugin* createPlugin() { return new PluginCatch(); }

END_NAMESPACE_DISTRHO
