#ifndef DISTRHO_PLUGIN_INFO_H_INCLUDED
#define DISTRHO_PLUGIN_INFO_H_INCLUDED

#define DISTRHO_PLUGIN_BRAND           "wake effects"
#define DISTRHO_PLUGIN_NAME            "pump HUSH Spectral Denoise"   // hosts identify plugins by the ids below, not the name
#define PUMP_PLUGIN_KIND               "Spectral Denoise"   // shown next to the tag in the window
#define PUMP_PLUGIN_ABOUT              "Spectral denoiser and noise-as-instrument: learn a noise profile (or let it track the floor), gate every FFT bin with a soft knee, then bend it: exaggerated musical noise, smeared partials, a frozen noise drone, bin crush, phase scramble, tonal or noisy only, a tempo-synced pump, and a listen mode for the removed ghost."
#define DISTRHO_PLUGIN_URI             "https://github.com/matthettich/pump#hush"
#define DISTRHO_PLUGIN_CLAP_ID         "com.wake.pump.hush"
#define DISTRHO_PLUGIN_BRAND_ID        Wake
#define DISTRHO_PLUGIN_UNIQUE_ID       pmHU

#define DISTRHO_PLUGIN_HAS_UI          1
#define DISTRHO_PLUGIN_IS_RT_SAFE      1
#define DISTRHO_PLUGIN_NUM_INPUTS      2
#define DISTRHO_PLUGIN_NUM_OUTPUTS     2
#define DISTRHO_PLUGIN_WANT_LATENCY    1
#define DISTRHO_PLUGIN_WANT_TIMEPOS    1   // the PUMP gate follows the host tempo
#define DISTRHO_PLUGIN_WANT_PROGRAMS   0   // see PumpPlugin.hpp: host programs reset everything in Live
#define DISTRHO_PLUGIN_WANT_STATE      1   // the learned noise profile
#define DISTRHO_PLUGIN_WANT_FULL_STATE 1
#define DISTRHO_PLUGIN_WANT_DIRECT_ACCESS 1

#define DISTRHO_UI_USE_NANOVG          1
#define DISTRHO_UI_USER_RESIZABLE      1
#define DISTRHO_UI_DEFAULT_WIDTH       940
#define DISTRHO_UI_DEFAULT_HEIGHT      480

#define DISTRHO_PLUGIN_VST3_CATEGORIES "Fx|Restoration"
#define DISTRHO_PLUGIN_CLAP_FEATURES   "audio-effect", "restoration", "stereo"
#define DISTRHO_PLUGIN_AU_TYPE         aufx

#endif
