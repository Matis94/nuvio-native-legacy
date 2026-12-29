#include <bits/functexcept.h>

// Newer libstdc++ headers call this helper when an allocation size overflows.
// The webOS 5 runtime lacks it. Report the failed allocation using its older
// C++ runtime entry point. The linker redirects only this adapter's calls.
extern "C" __attribute__((visibility("hidden"))) [[noreturn]]
void __wrap__ZSt28__throw_bad_array_new_lengthv() {
  std::__throw_bad_alloc();
}
