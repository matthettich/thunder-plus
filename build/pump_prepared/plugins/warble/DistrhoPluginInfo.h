#ifndef DISTRHO_PLUGIN_INFO_H_INCLUDED
#define DISTRHO_PLUGIN_INFO_H_INCLUDED

#define DISTRHO_PLUGIN_BRAND           "wake effects"
#define DISTRHO_PLUGIN_NAME            "pump WARBLE Tape Warble"   // hosts identify plugins by the ids below, not the name
#define PUMP_PLUGIN_KIND               "Tape Warble"   // shown next to the tag in the window
#define PUMP_PLUGIN_ABOUT              "Tape warble: wow, flutter and drift on a modulated delay, tape saturation, bandwidth loss, hiss and dropouts, one AGE knob for all of them, a BLOOM that makes the effect take hold slowly, and a tape stop."
#define DISTRHO_PLUGIN_URI             "https://github.com/matthettich/pump#warble"
#define DISTRHO_PLUGIN_CLAP_ID         "com.wake.pump.warble"
#define DISTRHO_PLUGIN_BRAND_ID        Wake
#define DISTRHO_PLUGIN_UNIQUE_ID       pmWA

#define DISTRHO_PLUGIN_HAS_UI          1
#define DISTRHO_PLUGIN_IS_RT_SAFE      1
#define DISTRHO_PLUGIN_NUM_INPUTS      2
#define DISTRHO_PLUGIN_NUM_OUTPUTS     2
#define DISTRHO_PLUGIN_WANT_LATENCY    1
#define DISTRHO_PLUGIN_WANT_TIMEPOS    1   // synced rates and the BLOOM time follow the host tempo
#define DISTRHO_PLUGIN_WANT_PROGRAMS   0   // see PumpPlugin.hpp: host programs reset everything in Live
#define DISTRHO_PLUGIN_WANT_STATE      1
#define DISTRHO_PLUGIN_WANT_FULL_STATE 1
#define DISTRHO_PLUGIN_WANT_DIRECT_ACCESS 1

#define DISTRHO_UI_USE_NANOVG          1
#define DISTRHO_UI_USER_RESIZABLE      1
#define DISTRHO_UI_DEFAULT_WIDTH       1000
#define DISTRHO_UI_DEFAULT_HEIGHT      572

#define DISTRHO_PLUGIN_VST3_CATEGORIES "Fx|Modulation"
#define DISTRHO_PLUGIN_CLAP_FEATURES   "audio-effect", "chorus", "distortion", "stereo"
#define DISTRHO_PLUGIN_AU_TYPE         aufx

#endif
