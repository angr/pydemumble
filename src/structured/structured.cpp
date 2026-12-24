#include "structured.h"

#include "llvm/Demangle/Demangle.h"
#include "rust_legacy_demangle.h"

#include <cstdlib>

namespace pydemumble {
namespace structured {

namespace {

#define PYDEMUMBLE_ENUM(Name, IsFlag) const TagInfo Name##Tags[] = {
#define PYDEMUMBLE_TAG(Name, Value) {#Name, Value},
#define PYDEMUMBLE_ENUM_END()                                                                                         \
  { nullptr, 0 }                                                                                                       \
  }                                                                                                                    \
  ;
#include "tags.def"
#undef PYDEMUMBLE_ENUM
#undef PYDEMUMBLE_TAG
#undef PYDEMUMBLE_ENUM_END

} // namespace

#define PYDEMUMBLE_ENUM(Name, IsFlag) {#Name, IsFlag, Name##Tags},
#define PYDEMUMBLE_TAG(Name, Value)
#define PYDEMUMBLE_ENUM_END()
const EnumInfo Enums[] = {
#include "tags.def"
    {nullptr, false, nullptr}};
#undef PYDEMUMBLE_ENUM
#undef PYDEMUMBLE_TAG
#undef PYDEMUMBLE_ENUM_END

bool demangle(std::string_view Mangled, Builder &B) {
  // We try the demanglers in the same order as `demangle()` of the Python module, so that a name of another
  // language is never read as a C++ name.
  if (Mangled.find('\0') != std::string_view::npos)
    return false;
  if (char *Rust = rustLegacyDemangle(Mangled)) {
    std::free(Rust);
    return false;
  }
  OutputBudgetScope Budget;
  Builder::Mark M = B.mark();
  bool Ok = demangleItanium(Mangled, B);
  if (!Ok && !Budget.exhausted() && !Mangled.empty() && (Mangled[0] == '?' || Mangled[0] == '.'))
    Ok = demangleMicrosoft(Mangled, B);
  // The first item of a symbol is its text.
  if (Ok && (Budget.exhausted() || B.Tokens[M.NumTokens + 1].N > MaxTextLength)) {
    B.rollback(M);
    return false;
  }
  return Ok;
}

} // namespace structured
} // namespace pydemumble
