#ifndef DISTRHO_PLUGIN_INFO_H_INCLUDED
#define DISTRHO_PLUGIN_INFO_H_INCLUDED

#define DISTRHO_PLUGIN_BRAND           "wake effects"
#define DISTRHO_PLUGIN_NAME            "pump CATCH Attack Hold Delay"   // hosts identify plugins by the ids below, not the name
#define PUMP_PLUGIN_KIND               "Attack Hold Delay"   // shown next to the tag in the window
#define PUMP_PLUGIN_ABOUT              "Attack-triggered hold delay: every new attack grabs a short slice of the audio and repeats it until the next attack. TIME or a note division sets the slice, DUTY gates each repeat, DECAY fades the hold out, SENSE sets how soft an attack still triggers."
#define DISTRHO_PLUGIN_URI             "https://github.com/matthettich/pump#catch"
#define DISTRHO_PLUGIN_CLAP_ID         "com.wake.pump.catch"
#define DISTRHO_PLUGIN_BRAND_ID        Wake
#define DISTRHO_PLUGIN_UNIQUE_ID       pmCT

#define DISTRHO_PLUGIN_HAS_UI          1
#define DISTRHO_PLUGIN_IS_RT_SAFE      1
#define DISTRHO_PLUGIN_NUM_INPUTS      2
#define DISTRHO_PLUGIN_NUM_OUTPUTS     2
#define DISTRHO_PLUGIN_WANT_LATENCY    1
#define DISTRHO_PLUGIN_WANT_TIMEPOS    1   // a synced TIME follows the host tempo
#define DISTRHO_PLUGIN_WANT_PROGRAMS   0   // see PumpPlugin.hpp: host programs reset everything in Live
#define DISTRHO_PLUGIN_WANT_STATE      1
#define DISTRHO_PLUGIN_WANT_FULL_STATE 1
#define DISTRHO_PLUGIN_WANT_DIRECT_ACCESS 1

#define DISTRHO_UI_USE_NANOVG          1
#define DISTRHO_UI_USER_RESIZABLE      1
#define DISTRHO_UI_DEFAULT_WIDTH       760
#define DISTRHO_UI_DEFAULT_HEIGHT      384

#define DISTRHO_PLUGIN_VST3_CATEGORIES "Fx|Delay"
#define DISTRHO_PLUGIN_CLAP_FEATURES   "audio-effect", "delay", "stereo"
#define DISTRHO_PLUGIN_AU_TYPE         aufx

#endif
