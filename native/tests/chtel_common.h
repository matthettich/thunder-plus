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
inline std::string chtelSong() { std::string s = chlvlSong(); return s.substr(0, s.find("\"chainPatch\":")) + "\"chainPatch\":" + chtelPatch() + "}"; }
}  // namespace lt
#endif
