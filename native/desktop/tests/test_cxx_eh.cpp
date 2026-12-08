// MAC-EH (8 Dec): a catch (const std::exception&) in a binary that links the core must catch libc++'s exceptions. On macOS arm64 it did not while the core's -fexceptions -fno-rtti
// files emitted their own typeinfo for std::exception (core/CMakeLists.txt): every such catch in the shell (a thread that cannot start, a bad number, a file error) aborted the app.
#include <new>
#include <stdexcept>
#include <string>
#include <system_error>
#include "check.h"

int main() {
  int n = 0;
  try { throw std::runtime_error("x"); } catch (const std::exception&) { n++; }
  try { throw std::system_error(std::make_error_code(std::errc::resource_unavailable_try_again), "y"); } catch (const std::exception&) { n++; }
  try { (void)std::stoi("not a number"); } catch (const std::exception&) { n++; }   // thrown inside libc++ itself
  try { throw std::bad_alloc(); } catch (const std::bad_alloc&) { n++; }
  CHECK(n == 4, "every exception was caught (%d of 4)", n);
  DONE("desktop_cxx_eh");
}
