// The C++ enums of tags.def. Only the demanglers include this file, because the member names collide with
// macros of windows.h.
#ifndef PYDEMUMBLE_STRUCTURED_TAGS_H
#define PYDEMUMBLE_STRUCTURED_TAGS_H

namespace pydemumble {
namespace structured {

#define PYDEMUMBLE_ENUM(Name, IsFlag) enum class Name : int {
#define PYDEMUMBLE_TAG(Name, Value) Name = Value,
#define PYDEMUMBLE_ENUM_END() };
#include "tags.def"
#undef PYDEMUMBLE_ENUM
#undef PYDEMUMBLE_TAG
#undef PYDEMUMBLE_ENUM_END

} // namespace structured
} // namespace pydemumble

#endif
