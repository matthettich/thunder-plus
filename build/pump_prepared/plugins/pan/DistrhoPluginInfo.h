#ifndef DISTRHO_PLUGIN_INFO_H_INCLUDED
#define DISTRHO_PLUGIN_INFO_H_INCLUDED

#define DISTRHO_PLUGIN_BRAND           "wake effects"
#define DISTRHO_PLUGIN_NAME            "pump PAN Auto Pan"   // hosts identify plugins by the ids below, not the name
#define PUMP_PLUGIN_KIND               "Auto Pan"   // shown next to the tag in the window
#define PUMP_PLUGIN_ABOUT              "Auto pan: balance, pan, rotate or Haas-delay positioning moved by a tempo-synced LFO (sine, triangle, square, saws, random, drift, bouncing ball), an input-level follower and transient retrigger, bass kept in the centre, pan law, mix."
#define DISTRHO_PLUGIN_URI             "https://github.com/matthettich/pump#pan"
#define DISTRHO_PLUGIN_CLAP_ID         "com.wake.pump.pan"
#define DISTRHO_PLUGIN_BRAND_ID        Wake
#define DISTRHO_PLUGIN_UNIQUE_ID       pmPN

#define DISTRHO_PLUGIN_HAS_UI          1
#define DISTRHO_PLUGIN_IS_RT_SAFE      1
#define DISTRHO_PLUGIN_NUM_INPUTS      2
#define DISTRHO_PLUGIN_NUM_OUTPUTS     2
#define DISTRHO_PLUGIN_WANT_LATENCY    1
#define DISTRHO_PLUGIN_WANT_TIMEPOS    1   // synced rates follow the host tempo and the LFO locks to the song position
#define DISTRHO_PLUGIN_WANT_PROGRAMS   0   // see PumpPlugin.hpp: host programs reset everything in Live
#define DISTRHO_PLUGIN_WANT_STATE      1
#define DISTRHO_PLUGIN_WANT_FULL_STATE 1
#define DISTRHO_PLUGIN_WANT_DIRECT_ACCESS 1

#define DISTRHO_UI_USE_NANOVG          1
#define DISTRHO_UI_USER_RESIZABLE      1
#define DISTRHO_UI_DEFAULT_WIDTH       900
#define DISTRHO_UI_DEFAULT_HEIGHT      448

#define DISTRHO_PLUGIN_VST3_CATEGORIES "Fx|Modulation"
#define DISTRHO_PLUGIN_CLAP_FEATURES   "audio-effect", "panner", "stereo"
#define DISTRHO_PLUGIN_AU_TYPE         aufx

#endif
