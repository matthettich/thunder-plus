// n1/chains-readouts: shared by test_live_chtel.cpp and test_live_chtel_alloc.cpp: a song whose chains patch has, for tracks 1 and 2, the chain
//   Track In -> Utility (gain -10 dB, modulated by a Const of 0.1: +8.4 dB) -> Meter -> Limiter -> Utility (bypassed by its own _byp) -> Chain Out
// (ids i1 c1 u1 m1 l1 b1 o1 and i2 .. o2), the CHN flags on for both, and chlvl_common.h's test tap (tracks 0, 1 and 5).
#ifndef THUNDER_TESTS_CHTEL_COMMON_H
#define THUNDER_TESTS_CHTEL_COMMON_H
#include "chlvl_common.h"
namespace lt {
inline std::string chtelPatch() {
  std::string m, c;
  auto mod = [&](const std::string& id, const char* type, const std::string& params) { m += std::string(m.empty() ? "" : ",") + "{\"id\":\"" + id + "\",\"type\":\"" + type + "\",\"params\":{" + params + "}}"; };
  auto cab = [&](const std::string& a, const char* ap, const std::string& b, const char* bp) { c += std::string(c.empty() ? "" : ",") + "{\"from\":[\"" + a + "\",\"" + ap + "\"],\"to\":[\"" + b + "\",\"" + bp + "\"]}"; };
  for (int n = 1; n <= 2; n++) {
    const std::string s = std::to_string(n);
    mod("i" + s, "trackIn", "\"track\":" + s + ",\"pre\":0"); mod("c" + s, "const", "\"value\":0.1"); mod("u" + s, "utility", "\"gain\":-10"); mod("m" + s, "meter", "\"trim\":0");
    mod("l" + s, "limiter", "\"input\":0,\"ceil\":-0.3,\"rel\":0.15"); mod("b" + s, "utility", "\"gain\":0,\"_byp\":1"); mod("o" + s, "chainOut", "\"track\":" + s + ",\"level\":1");
    cab("c" + s, "out", "u" + s, "p:gain");
    const char* ch[] = {"i", "u", "m", "l", "b", "o"};
    for (int k = 0; k + 1 < 6; k++) { cab(ch[k] + s, "out", ch[k + 1] + s, "in"); cab(ch[k] + s, "outR", ch[k + 1] + s, "inR"); }
  }
  return "{\"format\":\"chains.patch\",\"version\":1,\"modules\":[" + m + "],\"cables\":[" + c + "]}";
}
// n1/chains-show: every module type with a native show() (CHAINS-TELEMETRY.md section 4), on track 1's chain:
//   i1 -> x1 (mixer, in1) -> s1 (smixer, in1; In 1 R from i1's outR) -> x2 (mixer: s1, the Blip drum b1, the Expressions e1 and e2) -> k1 (Sidechain Comp) -> p1 (comp, Pressure) -> t1 (transient)
//   -> q1 (ott) -> v1 (morph) -> o1 (Chain Out); Life f1 (gates 1..8) -> b1's triggers; e1 = "a * k1" of i1, e2 a text that does not compile; Sidechain Out so1 from i1 (send 1); Sidechain In n1 (Source:
//   track 1, not patched: it runs only while watched); Scopes sc1 (A i1 out, B i1 outR, Free, 20 ms) and sc2 (frozen; A i1 out) (n1/chains-scope). Track 2: i2 -> o2.
inline std::string chtelShowPatch() {
  std::string m, c;
  auto mod = [&](const std::string& id, const char* type, const std::string& params, const std::string& extra = "") { m += std::string(m.empty() ? "" : ",") + "{\"id\":\"" + id + "\",\"type\":\"" + type + "\",\"params\":{" + params + "}" + extra + "}"; };
  auto cab = [&](const std::string& a, const std::string& ap, const std::string& b, const std::string& bp) { c += std::string(c.empty() ? "" : ",") + "{\"from\":[\"" + a + "\",\"" + ap + "\"],\"to\":[\"" + b + "\",\"" + bp + "\"]}"; };
  mod("i1", "trackIn", "\"track\":1,\"pre\":0"); mod("x1", "mixer", "\"chans\":1"); mod("s1", "smixer", "\"chans\":1"); mod("f1", "life", ""); mod("b1", "blipdrum", "");
  mod("e1", "expr", "\"k1\":1", ",\"text\":\"a * k1\""); mod("e2", "expr", "", ",\"text\":\"a * (\""); mod("x2", "mixer", "\"chans\":4");
  mod("k1", "sccomp", ""); mod("p1", "comp", ""); mod("t1", "transient", ""); mod("q1", "ott", ""); mod("v1", "morph", ""); mod("o1", "chainOut", "\"track\":1,\"level\":1");
  mod("so1", "scout", "\"snd\":1,\"level\":1"); mod("n1", "scin", "\"sck\":9");
  mod("sc1", "scope", "\"time\":0.02,\"trig\":0"); mod("sc2", "scope", "\"freeze\":1");   // n1/chains-scope: a Scope sweeping (Free) on i1 (A) and i1's outR (B), one frozen from the start (A only)
  mod("i2", "trackIn", "\"track\":2,\"pre\":0"); mod("o2", "chainOut", "\"track\":2,\"level\":1");
  cab("i1", "out", "x1", "in1"); cab("x1", "out", "s1", "in1"); cab("i1", "outR", "s1", "in1R");
  for (int k = 1; k <= 8; k++) cab("f1", "g" + std::to_string(k), "b1", "t" + std::to_string(k));
  cab("i1", "out", "e1", "a"); cab("i1", "out", "e2", "a");
  cab("s1", "out", "x2", "in1"); cab("b1", "out", "x2", "in2"); cab("e1", "out", "x2", "in3"); cab("e2", "out", "x2", "in4");
  cab("x2", "out", "k1", "in");
  const char* ch[] = {"k1", "p1", "t1", "q1", "v1", "o1"};
  for (int k = 0; k + 1 < 6; k++) { cab(ch[k], "out", ch[k + 1], "in"); if (k) cab(ch[k], "outR", ch[k + 1], "inR"); }
  cab("i1", "out", "sc1", "a"); cab("i1", "outR", "sc1", "b"); cab("i1", "out", "sc2", "a");
  cab("i1", "out", "so1", "in"); cab("i1", "outR", "so1", "inR");
  cab("i2", "out", "o2", "in"); cab("i2", "outR", "o2", "inR");
  return "{\"format\":\"chains.patch\",\"version\":1,\"modules\":[" + m + "],\"cables\":[" + c + "]}";
}
inline std::string chtelShowSong() { std::string s = chlvlSong(); return s.substr(0, s.find("\"chainPatch\":")) + "\"chainPatch\":" + chtelShowPatch() + "}"; }
inline std::string chtelSong() { std::string s = chlvlSong(); return s.substr(0, s.find("\"chainPatch\":")) + "\"chainPatch\":" + chtelPatch() + "}"; }
}  // namespace lt
#endif
