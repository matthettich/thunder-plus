// PROBE (temporary, not for merge): does a local throw / catch work in a binary linked with each library?
#include <cstdio>
#include <stdexcept>
int main() {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  try { throw std::runtime_error("x"); } catch (const std::exception& e) { std::printf("caught %s\n", e.what()); return 0; }
  return 2;
}
