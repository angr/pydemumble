import enum as _enum

from .pydemumble import (
	_STRUCTURED_ENUMS,
	STRUCTURED_SCHEMA_VERSION,
	__version__,
	demangle,
	demangle_structured,
	demangle_structured_many,
)


def _make_enum(name):
	is_flag, members = _STRUCTURED_ENUMS[name]
	base = _enum.IntFlag if is_flag else _enum.IntEnum
	return base(name, members, module=__name__)


# The native module defines the members. See __init__.pyi for the values.
Scheme = _make_enum("Scheme")
SymbolKind = _make_enum("SymbolKind")
TypeKind = _make_enum("TypeKind")
ComponentKind = _make_enum("ComponentKind")
MemberKind = _make_enum("MemberKind")
Access = _make_enum("Access")
TagKind = _make_enum("TagKind")
CallingConvention = _make_enum("CallingConvention")
RefQualifier = _make_enum("RefQualifier")
Qualifier = _make_enum("Qualifier")
FunctionFlag = _make_enum("FunctionFlag")

# Positions in a Symbol tuple
SYM_TEXT = 0
SYM_SCHEME = 1
SYM_KIND = 2
SYM_NAME_TEXT = 3
SYM_NAME = 4
SYM_FUNCTION = 5
SYM_TYPE = 6
SYM_MEMBER = 7
SYM_ACCESS = 8
SYM_NAME_KIND = 9
SYM_THUNK = 10
SYM_CLONE_SUFFIX = 11

# Positions in a Type tuple
TYPE_KIND = 0
TYPE_QUALS = 1
TYPE_TEXT = 2
TYPE_INNER = 2
NAMED_TAG = 3
NAMED_NAME = 4
INTEGER_VALUE = 3
MEMBER_POINTER_CLASS = 3
ARRAY_LENGTH = 3
FN_RETURN = 2
FN_PARAMS = 3
FN_CALLING_CONVENTION = 4
FN_VARIADIC = 5
FN_THIS_QUALS = 6
FN_REF_QUALIFIER = 7
FN_FLAGS = 8

# Positions in a Component tuple
COMP_KIND = 0
COMP_TEXT = 1
COMP_BASE = 2
COMP_TEMPLATE_ARGS = 3
COMP_DETAIL = 4
COMP_ABI_TAGS = 5

# Positions in a Thunk tuple
THUNK_STATIC_OFFSET = 0
THUNK_VTORDISP_OFFSET = 1
THUNK_VBPTR_OFFSET = 2
THUNK_VBOFFSET_OFFSET = 3
THUNK_VTABLE_OFFSET = 4
THUNK_THIS_ADJUSTMENT = 5
THUNK_VCALL_OFFSET = 6
THUNK_RETURN_ADJUSTMENT = 7
THUNK_RETURN_VCALL_OFFSET = 8

# The spelling of each CallingConvention in the demangled text
CALLING_CONVENTION_KEYWORDS = (
	None,
	"__cdecl",
	"__pascal",
	"__thiscall",
	"__stdcall",
	"__fastcall",
	"__clrcall",
	"__eabi",
	"__vectorcall",
	"__regcall",
	"__attribute__((__swiftcall__))",
	"__attribute__((__swiftasynccall__))",
)

# The spelling of each TagKind in the demangled text
TAG_KEYWORDS = (None, "class", "struct", "union", "enum")
