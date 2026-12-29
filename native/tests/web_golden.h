// The page's plain sequencer goldens (tests/golden/seq-<id>.json, made by the web's tools/seq-golden.mjs): the pin's own copy (native/tests/web-ref/seq-<id>.json) when it has one,
// else the root's. A web fix that changes a golden is pinned ahead of the root's copy, as the core is (web-ref-check.mjs GOLDENS compares the two and KNOWN-DRIFT.json records why).
#ifndef THUNDER_TESTS_WEB_GOLDEN_H
#define THUNDER_TESTS_WEB_GOLDEN_H
#include <fstream>
#include <string>
inline std::string webGolden(const std::string& root, const std::string& id) {
  const std::string p = root + "/native/tests/web-ref/seq-" + id + ".json"; std::ifstream f(p); return f ? p : root + "/tests/golden/seq-" + id + ".json"; }
#endif
