// PumpOffline (Fable review, 11 Dec; fxpump.cpp "OFFLINE THREADS"). While one is alive on a thread, that thread's PumpGates WAIT for pump's control gate and hold it (always ok) instead of taking the audio
// gate that never waits: for a thread that is not the process's one audio thread (an offline render beside a live host, or beside another render). Never on an audio thread: it takes a mutex. Scopes nest.
// Its own small header: render_api.cpp has a function called pump() and cannot include fx/pumpfx.h (namespace pump).
#ifndef THUNDER_FX_PUMP_OFFLINE_H
#define THUNDER_FX_PUMP_OFFLINE_H
namespace thunder {
struct PumpOffline { PumpOffline(); ~PumpOffline(); PumpOffline(const PumpOffline&) = delete; PumpOffline& operator=(const PumpOffline&) = delete; };
}  // namespace thunder
#endif
