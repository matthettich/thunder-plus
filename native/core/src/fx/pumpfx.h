// PumpSlot (U18): the state of ONE pump effect in a slot of the track-effect host, the C++ of the worklet's `s` object for a pump slot (index.html TFX_SRC:
// pumpNew, pumpRun, pumpRest, restDelay; `s.pu` is the handle, `s.rd` the rest delay line). Private to core/src/fx. The logic that runs a slot is FxHost's
// (fxpump.cpp); this is the data, the instance's life (make, renew, free) and the one gate that keeps the control thread out of pump's shared tables while the
// audio thread is in them (see the REAL-TIME block of fxpump.cpp).
#ifndef THUNDER_FX_PUMPFX_H
#define THUNDER_FX_PUMPFX_H
#include <atomic>
#include <memory>
#include <mutex>
#include <string>

#include "fx/fxhost.h"
#include "fx/pump_offline.h"

namespace thunder {

constexpr int kPumpRestMax = 8192;   // pumpRest: a latency above this is never rested (the JS's `lat > 8192`)

// ---- PS (1 Dec): the pump spare ----------------------------------------------------------------------------------------------------------------------
// A pump slot that rests gets a SPARE: a fresh instance made on the control thread (pump_prepare) with exactly what renew() would stage at the wake, so the wake adopts it (pump_adopt: a pointer swap in the handle table)
// instead of pump_free + pump_new in the audio thread. The box is shared by the slot and the requests queued for it, so a request can never reach a slot that is gone (the last holder, always on the control side, discards the spare).
uint64_t spare_hash(int pt, double sr, int npv, const float* pv, int bi, bool byp, uint64_t stHash);
struct SpareRec { void* inst; uint64_t hash; };   // made by the control thread, handed to the audio thread through SpareBox::spare; the audio thread never frees one (it hands it back: SpareBack)
struct SpareBox {
  std::atomic<SpareRec*> spare{nullptr};          // the ready instance (control: publish by exchange; audio: take by exchange)
  std::atomic<uint32_t> gen{0};                   // audio: counts the requests posted; a request with an older number is out of date
  std::atomic<bool> resting{false};               // audio: the slot is resting now (a spare made for a slot that has woken is not published)
  std::atomic<bool> dead{false};                  // control: the slot is destroyed
  // immutable once the slot is made (never written by the audio thread): the state texts renew() gives a fresh instance (MASTER's analysis, TUNE's notes), and their hash
  std::string stKey[2], stVal[2]; int nSt = 0; uint64_t stHash = 0;
  ~SpareBox();                                    // control side: discards a spare nobody took
};

struct PumpSlot {
  int h = -1;                 // s.pu: pump's handle, -1 none
  int pt = 0, bi = -1, npv = 0;   // s.pt, s.bi (the parameter that is the plugin's own bypass, -1: METER has none), pv.length
  bool byp = false, dirty = false, fxo = false, pch = false, pd = false, cr = false, clk = false;   // s.byp, s.dirty, s.fxo, s.pch, s.pd, s.cr, s.clk
  int sck = 0, rs = 0;        // s.sck (COMP's External sidechain source: 0 none, 1..8 a send, 9 + t track t), s.rs (0 runs, 1 rests, 2 wakes)
  double wm = 0, up = 0;      // s.wm (the warm-up samples left), s.up (the latency of the pump slots before this one)
  float pv[kPumpMaxParams];   // s.pv: every parameter value in the plugin's order (written into pump_values as float32)
  // s.rd: the rest delay line {n: latency, m: n + 128, L, R, w, ok, sig}. The buffers are made with the slot (the JS makes them when a rest begins).
  bool hasRd = false; int rn = 0, rm = 0, rw = 0, rok = 0, rsig = 0;
  float* rbl = nullptr; float* rbr = nullptr;
  std::string stKey[2], stVal[2]; int nSt = 0;   // FX1: the state texts (pumpNew: pumpState for each `pst` key), given again to a fresh instance
  void giveState();                              // pump_state_set for each text on instance h (inside the gate)
  bool ll = false, llRes = false;                // LOW LATENCY (FxEntry::ll / llRes, fixed for the slot's life): every instance of the slot (make, renew, an adopted spare) gets pump MASTER's low-latency command
  void giveLowLat();                             // pump_hold(h, 3, 4, 1, llRes) when ll, right after the instance is made (inside the gate; allocation-free in pump)
  // PS (1 Dec, the pump spare; fxpump.cpp, docs/port/PP-NOTES.md): the box the control thread leaves a ready instance in while this slot rests. Made by make(); the audio thread reads `box` and `spareDue`, the control side the box.
  std::shared_ptr<SpareBox> box;
  bool spareDue = false;                         // a request for a spare is owed (the ring was full): asked again at the next block while resting
  uint64_t stageHash(double sr, bool byp) const; // what renew() would stage for `sr` and `byp` (the type, the rate, the values, the bypass, the state texts), hashed

  // Control thread: stages pv (and the bypass) and calls pump_new. nullptr: pump refused (the JS leaves such a slot out of the chain: the sound passes).
  static PumpSlot* make(const FxEntry& e, double sr);
  // Control thread: the latency pumpLatencyOf reports for an entry (a temporary instance staged with pv, no bypass of its own), -1 when refused.
  static int probeLatency(const FxEntry& e, double sr);
  ~PumpSlot();                // control thread: pump_free
  // Audio thread, inside a PumpGate: a fresh instance with the slot's settings (the JS's pump_free + pumpNew). false: pump refused (h = -1).
  bool renew(double sr);
  PumpSlot(const PumpSlot&) = delete; PumpSlot& operator=(const PumpSlot&) = delete;
  PumpSlot() = default;
};

// The audio thread's entry into pump's shared tables (the handle table, pump_io, the stage): the whole of a block's pump work happens inside one. `ok` is false
// while the control thread is making or freeing an instance: the audio thread then leaves its pump slots alone for that block (they pass the sound) and does not wait.
// PumpOffline (Fable review, 11 Dec; fxpump.cpp OFFLINE THREADS): while one is alive on a thread, that thread's PumpGates WAIT for the control gate and hold it (always ok) instead of the audio gate that
// never waits. For a thread that is not the process's audio thread (an offline render beside a live host). Never on an audio thread: it takes a mutex. Scopes nest.
// (declared in fx/pump_offline.h, which this header includes: render_api.cpp cannot include this one, its own pump() meets namespace pump)
struct PumpGate { explicit PumpGate(bool use, bool audioBlock = true); ~PumpGate(); bool ok, used, guarded, ctl; PumpGate(const PumpGate&) = delete; PumpGate& operator=(const PumpGate&) = delete; };

#ifndef NDEBUG
// NAT-003 (debug builds only): how many times a second thread entered a PumpGate (audioBlock: the per-block audio entries; FxHost::set passes false, tests call it from a control thread) while another was inside one; and whether that asserts (default yes; a test turns it off to count).
unsigned pump_gate_overlaps();
void pump_gate_abort_on_overlap(bool on);
#endif

// U31: the …chains pump modules make and free their instances here (control thread, inside the gate)
int pump_make_staged(int pt, const float* pv, int npv, double sr);
void pump_free_ctl(int h);

// ML-3d (docs/port/MASTER-LEARN-NATIVE.md 3(d)): CONTROL thread only. Runs fn(user) with the pump gate held, as a pump_new does: the audio thread passes every pump slot of every host meanwhile (it never waits). fn may
// wait (the live host waits there for one quantum's answer). Used only while the transport is stopped and silent.
void pump_ctl_gated(void (*fn)(void*), void* user);

// pump's C entry points (wasm/pump_wasm.cpp), thin wrappers so the rest compiles without the library (no pump: every call is a no-op and a refused creation).
namespace pump {
bool available();
int nparams(int type);
int create(int type, double sr);   // pump_new
void destroy(int h);               // pump_free
float* stage();                    // pump_stage
int tel_len(int type);
int latency(int h);
const float* tel(int h);
void midi(int h, int frame, int status, int d1, int d2);
void transport(int h, double bpm, double ppq, int playing);
void hold(int h, int kind, float a, float b, float c, float d);
// ML: the sample feeds (pump_rings / pump_ring_pos / pump_ring_cap / pump_ring_read: pre / post spectra, scopes). Audio thread, inside a PumpGate; ring_read's pointer is pump's shared buffer (valid until the next call).
int rings(int h);
uint32_t ring_pos(int h, int k);
int ring_cap(int h, int k);
const float* ring_read(int h, int k, uint32_t from, int count);
void state_set(int h, const std::string& key, const std::string& value);
// ML-3d: pump_state_get (pump's shared text buffer: "key" in, the value out). Inside pump_ctl_gated only (the audio thread's renew writes the same buffer). false: no library.
bool state_get(int h, const std::string& key, std::string* out);
float* values(int h);
void commit(int h);
float* io(int ch);
void process(int h, int n, int sc);
// PS: the instance-in-advance API (prepare-pump.sh; host builds). prepare / prepare_state / discard: control thread, no gate. adopt: audio thread, inside an ok PumpGate, allocation-free.
void* prepare(int type, double sr, const float* values, int n);                  // pump_prepare: nullptr refused
void prepare_state(void* inst, const std::string& key, const std::string& value);   // pump_state_set's text rules, on a prepared instance
void* adopt(int h, void* inst);                                                  // inst takes handle h's place; what was there is returned (inst itself when h is stale)
void discard(void* inst);
}

// The ring pair of one FxHost (made by FxHost::setSpares, control thread, before the audio thread runs): requests audio -> control, handed-back instances audio -> control. Single producer (the audio thread), single consumer
// (serviceSpares, one at a time). Nothing here allocates or locks on the audio side; the slots of both rings are fixed-size.
struct SpareReq { std::shared_ptr<SpareBox> box; uint32_t gen = 0; int pt = 0; double sr = 0; int npv = 0, bi = -1; float pv[kPumpMaxParams]; };   // a COPY of what renew() would stage
struct SpareBack { void* inst; SpareRec* rec; };   // inst: an instance for pump_discard (the one a wake replaced, or a spare that did not match; may be null); rec: the record to delete
struct FxHost::SpareCtl {
  static constexpr uint32_t kReq = 8, kBack = 64;   // 8 requests in flight per host (a slot's older ones are skipped when a newer is queued); 64 hand-backs (one per wake, emptied at every service)
  SpareReq req[kReq]; std::atomic<uint32_t> rh{0}, rt{0};
  SpareBack back[kBack]; std::atomic<uint32_t> bh{0}, bt{0};
  std::mutex mu;                                    // the control side's: one serviceSpares at a time
};

}  // namespace thunder
#endif
