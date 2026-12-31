"""
Type stubs of pydemumble.

`demangle_structured()` returns nested tuples. Each tuple has a fixed layout, which the type aliases below specify.
The tags inside the tuples are plain ints that compare equal to the members of the enums below.
"""

from collections.abc import Sequence
from enum import IntEnum, IntFlag
from typing import Literal, TypeAlias

__version__: str

# The version of the tuple layouts and the tag values. It changes when a layout or a tag value changes.
STRUCTURED_SCHEMA_VERSION: int

class Scheme(IntEnum):
	ITANIUM = 1
	MICROSOFT = 2

class SymbolKind(IntEnum):
	# Kinds 1 to 8 are functions; `Symbol[SYM_FUNCTION]` is only set for these kinds.
	FUNCTION = 1
	# Microsoft thunks
	ADJUSTOR_THUNK = 2
	VTORDISP_THUNK = 3
	VTORDISPEX_THUNK = 4
	VCALL_THUNK = 5
	# Itanium thunks
	NON_VIRTUAL_THUNK = 6
	VIRTUAL_THUNK = 7
	COVARIANT_THUNK = 8
	# A variable or a static data member
	DATA = 9
	VTABLE = 10
	VBTABLE = 11
	VTT = 12
	CONSTRUCTION_VTABLE = 13
	TYPEINFO = 14
	TYPEINFO_NAME = 15
	# Any other Microsoft RTTI object
	RTTI = 16
	GUARD_VARIABLE = 17
	TLS_INIT = 18
	TLS_WRAPPER = 19
	REFERENCE_TEMPORARY = 20
	STRING_LITERAL = 21
	# A mangled type that is not a symbol, such as "Pi"
	TYPE = 22
	OTHER = 23

class TypeKind(IntEnum):
	# Kinds 1 to 4 have their text at index 2.
	BUILTIN = 1
	NAMED = 2
	OTHER = 3
	INTEGER = 4
	# Kinds 5 to 9 have their inner type at index 2.
	POINTER = 5
	LVALUE_REFERENCE = 6
	RVALUE_REFERENCE = 7
	MEMBER_POINTER = 8
	ARRAY = 9
	FUNCTION = 10

class ComponentKind(IntEnum):
	NONE = 0
	IDENTIFIER = 1
	# An Itanium standard substitution such as "St" or "Ss"; it follows an IDENTIFIER component "std".
	STD_SUBSTITUTION = 2
	ANONYMOUS_NAMESPACE = 3
	# The enclosing function of a local entity, as rendered text
	LOCAL_SCOPE = 4
	LAMBDA = 5
	UNNAMED_TYPE = 6
	CONSTRUCTOR = 7
	DESTRUCTOR = 8
	# Itanium D0
	DELETING_DESTRUCTOR = 9
	# Microsoft ??_G
	SCALAR_DELETING_DESTRUCTOR = 10
	# Microsoft ??_E
	VECTOR_DELETING_DESTRUCTOR = 11
	VBASE_DESTRUCTOR = 12
	OPERATOR = 13
	CONVERSION_OPERATOR = 14
	LITERAL_OPERATOR = 15
	CONSTRUCTOR_CLOSURE = 16
	VECTOR_ITERATOR = 17
	VCALL_THUNK = 18
	DYNAMIC_INITIALIZER = 19
	DYNAMIC_ATEXIT_DESTRUCTOR = 20
	# A Microsoft backtick name such as "`vftable'" or "`RTTI Type Descriptor'"
	SPECIAL = 21
	OTHER = 22

class MemberKind(IntEnum):
	# The Itanium mangling does not say whether a function inside a class or a namespace is a member.
	UNKNOWN = 0
	NON_MEMBER = 1
	STATIC = 2
	# A non-static member. For Itanium names it may be virtual.
	INSTANCE = 3
	VIRTUAL = 4

class Access(IntEnum):
	NONE = 0
	PUBLIC = 1
	PROTECTED = 2
	PRIVATE = 3

class TagKind(IntEnum):
	NONE = 0
	CLASS = 1
	STRUCT = 2
	UNION = 3
	ENUM = 4

class CallingConvention(IntEnum):
	NONE = 0
	CDECL = 1
	PASCAL = 2
	THISCALL = 3
	STDCALL = 4
	FASTCALL = 5
	CLRCALL = 6
	EABI = 7
	VECTORCALL = 8
	REGCALL = 9
	SWIFT = 10
	SWIFT_ASYNC = 11

class RefQualifier(IntEnum):
	NONE = 0
	LVALUE = 1
	RVALUE = 2

class Qualifier(IntFlag):
	CONST = 1
	VOLATILE = 2
	RESTRICT = 4
	UNALIGNED = 8

class FunctionFlag(IntFlag):
	NOEXCEPT = 1
	EXTERN_C = 2
	# The mangled name does not have a parameter list, so the parameters are unknown.
	NO_PARAMETER_LIST = 4

# The spelling of each CallingConvention and each TagKind in the demangled text, indexed by the tag.
CALLING_CONVENTION_KEYWORDS: tuple[str | None, ...]
TAG_KEYWORDS: tuple[str | None, ...]

#
# Types
#
# Every Type tuple starts with (kind, qualifiers). `qualifiers` is a bit mask of Qualifier.
#

# (BUILTIN, qualifiers, name)
# `name` is the spelling in the demangled text, such as "unsigned __int64" or "long long".
BuiltinType: TypeAlias = tuple[Literal[TypeKind.BUILTIN], int, str]

# (NAMED, qualifiers, text, tag, name)
# `text` is the qualified name as it appears in the demangled text, without the class key.
# `tag` is the class key; it is NONE for Itanium names unless the name is mangled with a key.
NamedType: TypeAlias = tuple[Literal[TypeKind.NAMED], int, str, TagKind, tuple[Component, ...]]

# (OTHER, qualifiers, text)
# A type or a template argument that is only available as text, such as a decltype or an expression.
OtherType: TypeAlias = tuple[Literal[TypeKind.OTHER], int, str]

# (INTEGER, 0, text, value)
# An integer template argument. `value` is None if the mangled literal is not a decimal number.
IntegerArgument: TypeAlias = tuple[Literal[TypeKind.INTEGER], int, str, int | None]

# (POINTER | LVALUE_REFERENCE | RVALUE_REFERENCE, qualifiers, pointee)
PointerType: TypeAlias = tuple[
	Literal[TypeKind.POINTER, TypeKind.LVALUE_REFERENCE, TypeKind.RVALUE_REFERENCE], int, Type
]

# (MEMBER_POINTER, qualifiers, pointee, class_type)
# `pointee` is a FunctionType for a pointer to a member function.
MemberPointerType: TypeAlias = tuple[Literal[TypeKind.MEMBER_POINTER], int, Type, Type]

# (ARRAY, qualifiers, element, length)
# `length` is None if the bound is missing or is not a constant. A multi-dimensional array is an array of arrays.
ArrayType: TypeAlias = tuple[Literal[TypeKind.ARRAY], int, Type, int | None]

# (FUNCTION, qualifiers, return_type, parameters, calling_convention, variadic, this_qualifiers, ref_qualifier, flags)
# `return_type` is None if the mangled name does not have one.
# `parameters` is empty for "(void)" and does not include the ellipsis of a variadic function.
# `this_qualifiers` is a bit mask of Qualifier and `flags` is a bit mask of FunctionFlag.
FunctionType: TypeAlias = tuple[
	Literal[TypeKind.FUNCTION], int, Type | None, tuple[Type, ...], CallingConvention, bool, int, RefQualifier, int
]

Type: TypeAlias = BuiltinType | NamedType | OtherType | PointerType | MemberPointerType | ArrayType | FunctionType
TemplateArgument: TypeAlias = Type | IntegerArgument

#
# Names
#

# (kind, text, base, template_arguments, detail, abi_tags)
# `text` is the component as it appears in the demangled text, including template arguments and ABI tags.
# `base` is the name without template arguments and ABI tags; it is None if it is equal to `text`.
# `template_arguments` is None if the component is not a template specialization.
# `detail` is the target type of a CONVERSION_OPERATOR, the parameter types of an Itanium LAMBDA, the variant
# number of an Itanium constructor or destructor (the digit of C1, C2, D0, D1, ...), and None otherwise.
Component: TypeAlias = tuple[
	ComponentKind,
	str,
	str | None,
	tuple[TemplateArgument, ...] | None,
	Type | tuple[Type, ...] | int | None,
	tuple[str, ...],
]

# (static_offset, vtordisp_offset, vbptr_offset, vboffset_offset, vtable_offset,
#  this_adjustment, vcall_offset, return_adjustment, return_vcall_offset)
# The first five offsets are for Microsoft thunks and the last four offsets are for Itanium thunks.
# An offset that the thunk kind does not have is None.
Thunk: TypeAlias = tuple[
	int | None, int | None, int | None, int | None, int | None, int | None, int | None, int | None, int | None
]

#
# Symbols
#

# (text, scheme, kind, name_text, name, function, type, member, access, name_kind, thunk, clone_suffix)
# `text` is equal to `demangle(name)`.
# `name_text` is the qualified name as it appears in `text`, and `name` is its components, outermost first.
# `function` is the function type of a function or a thunk.
# `type` is the type of a Microsoft variable, the class of an Itanium vtable or typeinfo, or the type of a TYPE.
# `name_kind` is the kind of the last component of `name`; it tells constructors, destructors and operators apart.
# `clone_suffix` is the suffix of an Itanium clone, such as ".cold" or ".isra.0".
Symbol: TypeAlias = tuple[
	str,
	Scheme,
	SymbolKind,
	str | None,
	tuple[Component, ...],
	FunctionType | None,
	Type | None,
	MemberKind,
	Access,
	ComponentKind,
	Thunk | None,
	str | None,
]

# Positions in a Symbol
SYM_TEXT: Literal[0]
SYM_SCHEME: Literal[1]
SYM_KIND: Literal[2]
SYM_NAME_TEXT: Literal[3]
SYM_NAME: Literal[4]
SYM_FUNCTION: Literal[5]
SYM_TYPE: Literal[6]
SYM_MEMBER: Literal[7]
SYM_ACCESS: Literal[8]
SYM_NAME_KIND: Literal[9]
SYM_THUNK: Literal[10]
SYM_CLONE_SUFFIX: Literal[11]

# Positions in a Type
TYPE_KIND: Literal[0]
TYPE_QUALS: Literal[1]
TYPE_TEXT: Literal[2]
TYPE_INNER: Literal[2]
NAMED_TAG: Literal[3]
NAMED_NAME: Literal[4]
INTEGER_VALUE: Literal[3]
MEMBER_POINTER_CLASS: Literal[3]
ARRAY_LENGTH: Literal[3]
FN_RETURN: Literal[2]
FN_PARAMS: Literal[3]
FN_CALLING_CONVENTION: Literal[4]
FN_VARIADIC: Literal[5]
FN_THIS_QUALS: Literal[6]
FN_REF_QUALIFIER: Literal[7]
FN_FLAGS: Literal[8]

# Positions in a Component
COMP_KIND: Literal[0]
COMP_TEXT: Literal[1]
COMP_BASE: Literal[2]
COMP_TEMPLATE_ARGS: Literal[3]
COMP_DETAIL: Literal[4]
COMP_ABI_TAGS: Literal[5]

# Positions in a Thunk
THUNK_STATIC_OFFSET: Literal[0]
THUNK_VTORDISP_OFFSET: Literal[1]
THUNK_VBPTR_OFFSET: Literal[2]
THUNK_VBOFFSET_OFFSET: Literal[3]
THUNK_VTABLE_OFFSET: Literal[4]
THUNK_THIS_ADJUSTMENT: Literal[5]
THUNK_VCALL_OFFSET: Literal[6]
THUNK_RETURN_ADJUSTMENT: Literal[7]
THUNK_RETURN_VCALL_OFFSET: Literal[8]

def demangle(name: str) -> str:
	"""
	Demangle a C++, Rust or Swift symbol name. Returns an empty string if the name is not a mangled name.
	"""

def demangle_structured(name: str) -> Symbol | None:
	"""
	Demangle an Itanium or Microsoft C++ name into a Symbol.

	Returns None if `demangle(name)` does not treat the name as a C++ name, or if the name exceeds a limit of the
	structured demangler (see the README).
	"""

def demangle_structured_many(names: Sequence[str]) -> list[Symbol | None]:
	"""
	Demangle each name as `demangle_structured()` does. This function releases the GIL while it demangles.
	"""
