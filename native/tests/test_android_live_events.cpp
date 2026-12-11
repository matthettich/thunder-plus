// M4: the shell's JSON for the effect meter records (native/android/app/src/main/cpp/live_events.cpp): FXLVL -> fx.lvl, FXDYN -> fx.dyn. No Android, no engine: hand-built records
// (the layout the core posts is checked by test_live_meters2; here the decode of the same structs).
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "live_events.h"
#include "load_meter.h"
#include "thunder/live.h"

static int g_fail = 0;
#define CHECK(c, ...) do { if (!(c)) { g_fail++; std::printf("FAIL %s:%d: ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

int main() {
  using namespace tpa;
  std::string o;
  {   // 5 Dec: the CPU meter's two figures (load_meter.h): the peak hold (the old "load") and a ~1 s average ("loadAvg"). One slow block jumps the peak, the average barely moves.
    std::atomic<double> pk{0}, av{0};
    const double per = 128.0 / 48000;   // a render quantum
    for (int i = 0; i < 3000; i++) loadMeterUpdate(pk, av, 0.30, per);   // ~8 s of steady 30 %
    CHECK(std::fabs(pk.load() - 0.30) < 1e-6 && std::fabs(av.load() - 0.30) < 0.02, "steady load: peak %.3f avg %.3f", pk.load(), av.load());
    loadMeterUpdate(pk, av, 1.30, per);   // ONE slow block, 130 % of its period
    CHECK(pk.load() >= 1.30 - 1e-9, "the peak jumps over 100 %%: %.3f", pk.load());
    CHECK(av.load() < 0.40 && av.load() < pk.load(), "the average stays low after one slow block: avg %.3f peak %.3f", av.load(), pk.load());
    for (int i = 0; i < 1000; i++) loadMeterUpdate(pk, av, 1.20, per);   // sustained overload: both follow
    CHECK(av.load() > 1.0, "a sustained overload moves the average over 100 %%: %.3f", av.load());
    std::atomic<double> p2{0}, a2{0}; loadMeterUpdate(p2, a2, 0.5, 5.0);   // a block longer than tau: alpha caps at 1
    CHECK(std::fabs(a2.load() - 0.5) < 1e-12, "alpha is capped at 1");
  }
  {   // FXLVL: linear peaks, 8 numbers, seq and f carried, an absent slot is 0
    thunder_live_ev_fxlvl v; std::memset(&v, 0, sizeof v);
    v.h.type = THUNDER_LIVE_EV_FXLVL; v.h.bytes = sizeof v; v.h.seq = 77; v.h.f = 123456; v.track = 3; v.slots = 0x5;
    v.lvl[0] = 0.5f; v.lvl[2] = 0.125f; v.lvl[5] = -1.f; v.lvl[6] = NAN; v.lvl[7] = INFINITY;
    CHECK(eventToJson((const unsigned char*)&v, sizeof v, &o), "fxlvl decodes");
    CHECK(o == "{\"t\":\"fx.lvl\",\"seq\":77,\"f\":123456,\"tr\":3,\"a\":[0.5,0,0.125,0,0,0,0,0]}", "fx.lvl json: %s", o.c_str());
    CHECK(o.find('\n') == std::string::npos, "one line");
    v.track = 32; CHECK(eventToJson((const unsigned char*)&v, sizeof v, &o) && o.find("\"tr\":32") != std::string::npos, "master's effects are tr 32");
    v.track = 33; CHECK(!eventToJson((const unsigned char*)&v, sizeof v, &o), "a track above 32 is not forwarded");
    v.track = -1; CHECK(!eventToJson((const unsigned char*)&v, sizeof v, &o), "a negative track is not forwarded");
    v.track = 1; CHECK(!eventToJson((const unsigned char*)&v, sizeof v - 8, &o), "a short record is refused");
    CHECK(!eventIsCritical(THUNDER_LIVE_EV_FXLVL) && !eventIsCritical(THUNDER_LIVE_EV_FXDYN), "meters may be dropped first");
  }
  {   // 3 Dec: CLOCK -> {t:"clock", ..., fxLat}: the core's latency_frames, so the page delays its playhead by the sound's real delay
    thunder_live_ev_clock v; std::memset(&v, 0, sizeof v);
    v.h.type = THUNDER_LIVE_EV_CLOCK; v.h.bytes = sizeof v; v.h.seq = 5; v.h.f = 4800; v.wall_ns = 123456789; v.sr = 48000; v.out_lat = 768; v.under = 2; v.voices = 3; v.evt_dropped = 1; v.fx_lat = 2112;
    CHECK(eventToJson((const unsigned char*)&v, sizeof v, &o), "clock decodes");
    CHECK(o == "{\"t\":\"clock\",\"f\":4800,\"wallNs\":123456789,\"sr\":48000,\"outLat\":768,\"under\":2,\"voices\":3,\"dropped\":1,\"fxLat\":2112}", "clock json: %s", o.c_str());
    v.fx_lat = 0; CHECK(eventToJson((const unsigned char*)&v, sizeof v, &o) && o.find("\"fxLat\":0}") != std::string::npos, "no master latency: fxLat 0: %s", o.c_str());
    CHECK(!eventToJson((const unsigned char*)&v, sizeof v - 8, &o), "a record from the 48-byte layout is refused (short)");
  }
  {   // M3: CHLVL -> {t:"ch.lvl", seq, f, tr, in:[l,r], out:[l,r]}: linear peaks, non-finite and negative are 0, a track above 31 is not forwarded
    thunder_live_ev_chlvl v; std::memset(&v, 0, sizeof v);
    v.h.type = THUNDER_LIVE_EV_CHLVL; v.h.bytes = sizeof v; v.h.seq = 21; v.h.f = 96000; v.track = 5; v.in[0] = 0.8f; v.in[1] = 0.3f; v.out[0] = 0.4f; v.out[1] = 0.15f;
    CHECK(eventToJson((const unsigned char*)&v, sizeof v, &o), "chlvl decodes");
    CHECK(o == "{\"t\":\"ch.lvl\",\"seq\":21,\"f\":96000,\"tr\":5,\"in\":[0.8,0.3],\"out\":[0.4,0.15]}", "ch.lvl json: %s", o.c_str());
    CHECK(o.find('\n') == std::string::npos && !eventIsCritical(THUNDER_LIVE_EV_CHLVL), "one line, droppable");
    v.in[0] = NAN; v.in[1] = -1.f; v.out[0] = INFINITY; v.out[1] = 0.f;
    CHECK(eventToJson((const unsigned char*)&v, sizeof v, &o) && o.find("\"in\":[0,0],\"out\":[0,0]}") != std::string::npos, "non-finite and negative are 0: %s", o.c_str());
    v.track = 32; CHECK(!eventToJson((const unsigned char*)&v, sizeof v, &o), "track 32 is not a chains track");
    v.track = -1; CHECK(!eventToJson((const unsigned char*)&v, sizeof v, &o), "a negative track is not forwarded");
    v.track = 31; CHECK(eventToJson((const unsigned char*)&v, sizeof v, &o), "track 31 is the last");
    CHECK(!eventToJson((const unsigned char*)&v, sizeof v - 8, &o), "a short record is refused");
  }
  {   // M2: MASTERM -> {t:"master.lvl", ...}: the page's mstMeter fields; sup null without the flag; non-finite never printed
    thunder_live_ev_masterm v; std::memset(&v, 0, sizeof v);
    v.h.type = THUNDER_LIVE_EV_MASTERM; v.h.bytes = sizeof v; v.h.seq = 31; v.h.f = 192000;
    v.in_pk = 0.5f; v.out_pk = 0.25f; v.tp = 0.75f; v.in_lu = -14.5f; v.out_lu = -180.f; v.comp = -3.25f; v.comp_in = -200.f; v.lim = -0.5f; v.load = 0.015f;
    CHECK(eventToJson((const unsigned char*)&v, sizeof v, &o), "masterm decodes");
    CHECK(o == "{\"t\":\"master.lvl\",\"seq\":31,\"f\":192000,\"inPk\":0.5,\"outPk\":0.25,\"tp\":0.75,\"inLu\":-14.500,\"outLu\":-180.000,\"comp\":-3.250,\"compIn\":-200.000,\"lim\":-0.500,\"load\":0.015,\"sup\":null}", "master.lvl json: %s", o.c_str());
    CHECK(o.find('\n') == std::string::npos && !eventIsCritical(THUNDER_LIVE_EV_MASTERM), "one line, droppable");
    v.flags = 1; for (int b = 0; b < 48; b++) v.sup[b] = b * 0.5f;
    CHECK(eventToJson((const unsigned char*)&v, sizeof v, &o) && o.find("\"sup\":[0.000,0.500,1.000,") != std::string::npos && o.find(",23.500]}") != std::string::npos && o.back() == '}', "sup: 48 numbers: %s", o.c_str());
    int commas = 0; const size_t sp = o.find("\"sup\":["); for (size_t k = sp; k < o.size(); k++) if (o[k] == ',') commas++; CHECK(commas == 47, "47 commas in sup (%d)", commas);
    v.in_pk = NAN; v.out_pk = -1.f; v.tp = INFINITY; v.in_lu = -INFINITY; v.out_lu = NAN; v.comp = NAN; v.comp_in = INFINITY; v.lim = NAN; v.load = -2.f; v.sup[3] = NAN;
    CHECK(eventToJson((const unsigned char*)&v, sizeof v, &o) && o.find("inf") == std::string::npos && o.find("nan") == std::string::npos, "non-finite is never printed: %s", o.c_str());
    CHECK(o.find("\"inPk\":0,\"outPk\":0,\"tp\":0,\"inLu\":-180.000,\"outLu\":-180.000,\"comp\":0.000,\"compIn\":-200.000,\"lim\":0.000,\"load\":0,") != std::string::npos, "defaults: %s", o.c_str());
    CHECK(!eventToJson((const unsigned char*)&v, sizeof v - 8, &o), "a short record is refused");
  }
  {   // FXDYN: [slot, type string, red, in, out], dB as given (-180 = silence)
    thunder_live_ev_fxdyn v; std::memset(&v, 0, sizeof v);
    v.h.type = THUNDER_LIVE_EV_FXDYN; v.h.bytes = sizeof v; v.h.seq = 9; v.h.f = 48000; v.track = 2; v.n = 2;
    v.ent[0].slot = 1; v.ent[0].type = 7;   v.ent[0].red_db = 0.f;     v.ent[0].in_db = -12.3456f; v.ent[0].out_db = -180.f;
    v.ent[1].slot = 4; v.ent[1].type = 201; v.ent[1].red_db = -6.5f;   v.ent[1].in_db = -9.f;      v.ent[1].out_db = -3.0005f;
    CHECK(eventToJson((const unsigned char*)&v, sizeof v, &o), "fxdyn decodes");
    const char* c7 = thunder_fx_type_name(7); const char* c201 = thunder_fx_type_name(201);
    CHECK(c7 && c201 && !std::strcmp(c7, "comp") && !std::strcmp(c201, "pcomp"), "type names: %s %s", c7 ? c7 : "(null)", c201 ? c201 : "(null)");
    CHECK(o == "{\"t\":\"fx.dyn\",\"seq\":9,\"f\":48000,\"tr\":2,\"d\":[[1,\"comp\",0.000,-12.346,-180.000],[4,\"pcomp\",-6.500,-9.000,-3.000]]}" ||
          o == "{\"t\":\"fx.dyn\",\"seq\":9,\"f\":48000,\"tr\":2,\"d\":[[1,\"comp\",0.000,-12.346,-180.000],[4,\"pcomp\",-6.500,-9.000,-3.001]]}", "fx.dyn json: %s", o.c_str());
    // an entry with a type the core does not name, or a slot out of range, is left out; n is clamped to 8; non-finite dB are 0 / -180
    v.n = 4; v.ent[2].slot = 3; v.ent[2].type = -5; v.ent[3].slot = 9; v.ent[3].type = 7;
    CHECK(eventToJson((const unsigned char*)&v, sizeof v, &o) && o.find("[3,") == std::string::npos && o.find("[9,") == std::string::npos && o.find("[4,\"pcomp\"") != std::string::npos, "bad entries dropped: %s", o.c_str());
    v.n = 100; CHECK(eventToJson((const unsigned char*)&v, sizeof v, &o), "n clamped");
    v.n = 1; v.ent[0].red_db = NAN; v.ent[0].in_db = INFINITY; v.ent[0].out_db = -INFINITY;
    CHECK(eventToJson((const unsigned char*)&v, sizeof v, &o) && o.find("[[1,\"comp\",0.000,-180.000,-180.000]]") != std::string::npos, "non-finite dB: %s", o.c_str());
    v.n = 0; CHECK(eventToJson((const unsigned char*)&v, sizeof v, &o) && o.find("\"d\":[]}") != std::string::npos, "an empty list is valid JSON: %s", o.c_str());
    v.n = 1; v.track = 40; CHECK(!eventToJson((const unsigned char*)&v, sizeof v, &o), "bad track");
    v.track = 0; CHECK(!eventToJson((const unsigned char*)&v, 100, &o), "a short record is refused");
    // the longest line: 8 pump / modular entries stay one JSON line well under the queue's needs
    v.n = 8; for (int i = 0; i < 8; i++) { v.ent[i].slot = (int16_t)i; v.ent[i].type = 201; v.ent[i].red_db = -99.999f; v.ent[i].in_db = -179.999f; v.ent[i].out_db = -179.999f; }
    CHECK(eventToJson((const unsigned char*)&v, sizeof v, &o) && o.size() > 300 && o.back() == '}' && o.find("[7,\"pcomp\"") != std::string::npos, "8 entries: %zu bytes", o.size());
  }
  {   // N1: NOTES -> {t:"notes", f, n, dropped, ev:[{df, tr, pad, ii, fl, v, rate, ofs, dur}]} (PADFLASH-DESIGN 3.1)
    unsigned char buf[sizeof(thunder_live_ev_notes) + 12 * sizeof(thunder_live_notent)]; std::memset(buf, 0, sizeof buf);
    thunder_live_ev_notes* w = reinterpret_cast<thunder_live_ev_notes*>(buf); thunder_live_notent* e = reinterpret_cast<thunder_live_notent*>(buf + sizeof *w);
    w->h.type = THUNDER_LIVE_EV_NOTES; w->h.seq = 5; w->h.f = 96000; w->n = 2; w->dropped = 7; w->h.bytes = (uint16_t)(sizeof *w + 2 * sizeof *e);
    e[0].df = -12; e[0].track = 3; e[0].pad = 9; e[0].ii = 4; e[0].flags = THUNDER_LIVE_NF_ACC | THUNDER_LIVE_NF_POLY; e[0].vel = 200; e[0].rate = 1.5f; e[0].ofs = 128.f; e[0].dur = 0.f;
    e[1].df = 0; e[1].track = 31; e[1].pad = -1; e[1].ii = -1; e[1].flags = THUNDER_LIVE_NF_CHOP | THUNDER_LIVE_NF_REV | THUNDER_LIVE_NF_MIDI; e[1].vel = 255; e[1].rate = NAN; e[1].ofs = 0.25f; e[1].dur = INFINITY;
    const int n2 = (int)w->h.bytes;
    CHECK(eventToJson(buf, n2, &o), "notes decodes");
    CHECK(o == "{\"t\":\"notes\",\"f\":96000,\"n\":2,\"dropped\":7,\"ev\":[{\"df\":-12,\"tr\":3,\"pad\":9,\"ii\":4,\"fl\":6,\"v\":200,\"rate\":1.5,\"ofs\":128,\"dur\":0},"
               "{\"df\":0,\"tr\":31,\"pad\":-1,\"ii\":-1,\"fl\":25,\"v\":255,\"rate\":0,\"ofs\":0.25,\"dur\":0}]}", "notes json: %s", o.c_str());
    CHECK(o.find('\n') == std::string::npos && !eventIsCritical(THUNDER_LIVE_EV_NOTES), "one line, not critical");
    CHECK(!eventToJson(buf, n2 - 8, &o), "a record that holds fewer entries than n says is refused");
    w->n = 0; w->h.bytes = sizeof *w; CHECK(eventToJson(buf, (int)sizeof *w, &o) && o.find("\"ev\":[]}") != std::string::npos, "an empty list is valid JSON: %s", o.c_str());
    w->n = 60000; w->h.bytes = (uint16_t)sizeof buf; CHECK(eventToJson(buf, (int)sizeof buf, &o) && o.find("\"n\":12,") != std::string::npos, "n is clamped to 12: %s", o.substr(0, 60).c_str());
    CHECK(!eventToJson(buf, 10, &o), "a short header is refused");
  }
  {   // ML: a pump window's report as fx.tel (base64 float32, exact)
    thunder_live_fx_tel h; std::memset(&h, 0, sizeof h); h.size = sizeof h; h.track = 32; h.slot = 0; h.pump_type = 26; h.seq = 7; h.lat = 4454; h.n_t = 2; h.n_rings = 2; h.ring_n[0] = 0; h.ring_n[1] = 1; h.ring_pos[0] = 10; h.ring_pos[1] = 99; h.sr = 48000;
    const float t[2] = {1.0f, -2.5f}, r[1] = {0.5f};
    const std::string o = fxTelToJson(&h, t, r);
    CHECK(o == "{\"t\":\"fx.tel\",\"tr\":32,\"slot\":0,\"pt\":26,\"seq\":7,\"sr\":48000,\"lat\":4454,\"lost\":0,\"t64\":\"AACAPwAAIMA=\",\"rings\":[{\"k\":0,\"pos\":10,\"d64\":\"\"},{\"k\":1,\"pos\":99,\"d64\":\"AAAAPw==\"}]}", "fx.tel json: %s", o.c_str());
    h.n_rings = 0; h.n_t = 0; CHECK(fxTelToJson(&h, t, r).find("\"t64\":\"\",\"rings\":[]}") != std::string::npos, "an empty report is valid JSON");
  }
  {   // n1/spectrum-tap: a master window as scope (base64 float32 mono, exact)
    thunder_live_scope h; std::memset(&h, 0, sizeof h); h.size = sizeof h; h.frames = 2; h.sr = 48000; h.seq = 5; h.f = 123456; h.lapped = 1;
    const float m[2] = {1.0f, -2.5f};
    const std::string o = scopeToJson(&h, m);
    CHECK(o == "{\"t\":\"scope\",\"seq\":5,\"f\":123456,\"sr\":48000,\"n\":2,\"lapped\":1,\"b\":\"AACAPwAAIMA=\"}", "scope json: %s", o.c_str());
  }
  {   // n1/track-analysers: a track window is the scope event with `tr`
    thunder_live_tscope h; std::memset(&h, 0, sizeof h); h.size = sizeof h; h.track = 3; h.frames = 2; h.sr = 48000; h.seq = 5; h.f = 123456; h.lapped = 1;
    const float m[2] = {1.0f, -2.5f};
    const std::string o = trackScopeToJson(&h, m);
    CHECK(o == "{\"t\":\"scope\",\"tr\":3,\"seq\":5,\"f\":123456,\"sr\":48000,\"n\":2,\"lapped\":1,\"b\":\"AACAPwAAIMA=\"}", "track scope json: %s", o.c_str());
  }
  {   // n1/chains-readouts: a chains telemetry frame as chains.tel (the worklet's mods / shows / jacks / byp shapes; ids escaped)
    std::unique_ptr<thunder_live_chtel_frame> f(new thunder_live_chtel_frame()); std::memset(f.get(), 0, sizeof *f); f->size = sizeof *f; f->seq = 5; f->track = -1; f->nodes = 2; f->n_mods = 3;
    std::strcpy(f->mods[0].id, "m1"); std::strcpy(f->mods[1].id, "q\"x"); f->mods[1].flags = 1; std::strcpy(f->mods[2].id, "m3");
    f->n_pars = 1; f->pars[0].mod = 0; std::strcpy(f->pars[0].name, "gain"); f->pars[0].v = -1.6;
    f->n_shows = 1; f->shows[0].mod = 2; f->shows[0].n = 3; f->shows[0].v[0] = -3.5f; f->shows[0].v[1] = 0.f; f->shows[0].v[2] = -120.f;
    f->n_jacks = 2; f->jacks[0].mod = 0; f->jacks[0].dir = 0; std::strcpy(f->jacks[0].port, "out"); f->jacks[0].peak = 0.8f; f->jacks[1].mod = 2; f->jacks[1].dir = 1; std::strcpy(f->jacks[1].port, "scbus"); f->jacks[1].peak = 0.25f;
    const std::string o = chainsTelToJson(f.get());
    CHECK(o == "{\"t\":\"chains.tel\",\"seq\":5,\"tr\":-1,\"nodes\":2,\"dropped\":0,\"mismatch\":0,\"mods\":[[\"m1\",\"gain\",-1.6000000000000001]],\"shows\":[[\"m3\",[-3.5,0,-120]]],\"jacks\":[[\"m1\",\"out\",\"out\",0.800000012],[\"m3\",\"in\",\"scbus\",0.25]],\"byp\":[\"q\\\"x\"]}", "chains.tel json: %s", o.c_str());
    f->n_pars = 0; f->n_shows = 0; f->n_jacks = 0; f->n_mods = 0;
    CHECK(chainsTelToJson(f.get()).find("\"mods\":[],\"shows\":[],\"jacks\":[],\"byp\":[]}") != std::string::npos, "an empty frame is valid JSON");
    f->n_mods = 1; f->n_shows = 1; f->shows[0].mod = 0; f->shows[0].n = 1; f->shows[0].v[0] = INFINITY;
    CHECK(chainsTelToJson(f.get()).find("[\"m1\",[0]]") != std::string::npos, "a non-finite value is 0");
    // n1/chains-scope: a Scope picture after the displays, in the worklet's show() shape: the filter (NaN, outside +-1e6 -> 0) and Math.round(v * 1000) / 1000 as JSON.stringify prints it (node gave the string)
    f->n_scopes = 1; thunder_live_chtel_scope& sc = f->scopes[0]; sc.mod = 0; sc.has_b = 1; sc.seq = 7; sc.shown = 0.02;
    const float pv[9] = {0.1234f, -0.0004f, 0.0005f, -1.5f, NAN, 2e6f, -0.0105f, 123.25f, -999999.9f}; for (int k = 0; k < 9; k++) sc.v[k] = pv[k]; sc.v[511] = 0.9996f;
    std::string want = "[\"m1\",[0]],[\"m1\",[7,1,0.123,0,0.001,-1.5,0,0,-0.01,123.25,-999999.875"; for (int k = 9; k < 511; k++) want += ",0"; want += ",1,0.02]]],\"jacks\"";
    const std::string so = chainsTelToJson(f.get());
    CHECK(so.find(want) != std::string::npos, "chains.tel scope picture json: %s", so.substr(0, 200).c_str());
    f->n_mods = 0; CHECK(chainsTelToJson(f.get()).find("\"shows\":[]") != std::string::npos, "a picture of a module not in the table is left out");
  }
  {   // ML-3d: fx.state (the text escaped)
    thunder_live_fx_state h; std::memset(&h, 0, sizeof h); h.size = sizeof h; h.track = 32; h.slot = 1; h.pump_type = 23; std::snprintf(h.key, sizeof h.key, "analysis"); const char* t = "pumpmaster1;sec=1.0\"\\\n"; h.len = (int)std::strlen(t);
    const std::string o = fxStateToJson(&h, t);
    CHECK(o == "{\"t\":\"fx.state\",\"tr\":32,\"slot\":1,\"pt\":23,\"key\":\"analysis\",\"text\":\"pumpmaster1;sec=1.0\\\"\\\\\\u000a\"}", "fx.state json: %s", o.c_str());
  }
  {   // C4: a Resample take as chains.resample.chunk events (Left's pieces, then Right's) and the closing chains.resample (the id escaped)
    thunder_live_resample h; std::memset(&h, 0, sizeof h); h.size = sizeof h; h.track = 3; std::snprintf(h.id, sizeof h.id, "rs\"1"); h.frames = 2; h.bars = 4; h.pad = 7; h.slices = 16; h.sr = 48000; h.tempo = 133.5; h.dropped = 1;
    const float L[2] = {1.0f, -2.5f}, R[2] = {0.5f, 0.f}; std::vector<std::string> ev; resampleToJson(&h, L, R, 9, &ev);
    CHECK(ev.size() == 3, "two chunks and the closing event (%zu)", ev.size());
    if (ev.size() == 3) {
      CHECK(ev[0] == "{\"t\":\"chains.resample.chunk\",\"rid\":9,\"c\":0,\"off\":0,\"n\":2,\"b\":\"AACAPwAAIMA=\"}", "left chunk: %s", ev[0].c_str());
      CHECK(ev[1] == "{\"t\":\"chains.resample.chunk\",\"rid\":9,\"c\":1,\"off\":0,\"n\":2,\"b\":\"AAAAPwAAAAA=\"}", "right chunk: %s", ev[1].c_str());
      CHECK(ev[2] == "{\"t\":\"chains.resample\",\"rid\":9,\"tr\":3,\"id\":\"rs\\\"1\",\"n\":2,\"sr\":48000,\"bars\":4,\"tempo\":133.5,\"pad\":7,\"slices\":16,\"dropped\":1}", "closing event: %s", ev[2].c_str());
    }
    h.frames = kResampleChunk + 1; std::vector<float> big((size_t)h.frames, 0.25f); ev.clear(); resampleToJson(&h, big.data(), big.data(), 10, &ev);
    CHECK(ev.size() == 5 && ev[1].find("\"off\":262144,\"n\":1,") != std::string::npos && ev[3].find("\"c\":1,\"off\":262144,\"n\":1,") != std::string::npos, "a take one frame over a chunk: two pieces a side (%zu events)", ev.size());
  }
  std::printf(g_fail ? "FAILED: %d\n" : "ok\n", g_fail);
  return g_fail ? 1 : 0;
}
