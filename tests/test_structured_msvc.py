# demangle_structured() on Microsoft C++ names.

import pydemumble as p
from pydemumble import (
	Access,
	CallingConvention,
	ComponentKind,
	FunctionFlag,
	MemberKind,
	Qualifier,
	RefQualifier,
	Scheme,
	SymbolKind,
	TagKind,
	TypeKind,
)

INT = (TypeKind.BUILTIN, 0, "int")
VOID = (TypeKind.BUILTIN, 0, "void")


def structured(name):
	sym = p.demangle_structured(name)
	assert sym is not None
	assert len(sym) == 12
	assert sym[p.SYM_TEXT] == p.demangle(name)
	assert sym[p.SYM_SCHEME] == Scheme.MICROSOFT
	return sym


def identifier(text):
	return (ComponentKind.IDENTIFIER, text, None, None, None, ())


def function(ret, params, cc=CallingConvention.CDECL, variadic=False, this_quals=0, ref=RefQualifier.NONE, flags=0):
	return (TypeKind.FUNCTION, 0, ret, params, cc, variadic, this_quals, ref, flags)


def test_plain_member():
	sym = structured("?get@Klass@@QEBAHPEBD@Z")
	assert sym[p.SYM_KIND] == SymbolKind.FUNCTION
	assert sym[p.SYM_NAME_TEXT] == "Klass::get"
	assert sym[p.SYM_NAME] == (identifier("Klass"), identifier("get"))
	char_ptr = (TypeKind.POINTER, 0, (TypeKind.BUILTIN, Qualifier.CONST, "char"))
	assert sym[p.SYM_FUNCTION] == function(INT, (char_ptr,), this_quals=Qualifier.CONST)
	assert sym[p.SYM_TYPE] is None
	assert sym[p.SYM_MEMBER] == MemberKind.INSTANCE
	assert sym[p.SYM_ACCESS] == Access.PUBLIC
	assert sym[p.SYM_NAME_KIND] == ComponentKind.IDENTIFIER
	assert sym[p.SYM_THUNK] is None
	assert sym[p.SYM_CLONE_SUFFIX] is None


def test_static_member():
	sym = structured("?f@C@@SAHH@Z")
	assert sym[p.SYM_MEMBER] == MemberKind.STATIC
	assert sym[p.SYM_ACCESS] == Access.PUBLIC
	assert sym[p.SYM_FUNCTION] == function(INT, (INT,))


def test_protected_and_private_members():
	assert structured("?f@C@@IEAAXXZ")[p.SYM_ACCESS] == Access.PROTECTED
	assert structured("?f@C@@AEAAXXZ")[p.SYM_ACCESS] == Access.PRIVATE


def test_namespace_function():
	sym = structured("?f@ns@@YAHH@Z")
	assert sym[p.SYM_NAME] == (identifier("ns"), identifier("f"))
	assert sym[p.SYM_MEMBER] == MemberKind.NON_MEMBER
	assert sym[p.SYM_ACCESS] == Access.NONE


def test_constructor():
	sym = structured("??0Klass@@QEAA@H@Z")
	assert sym[p.SYM_NAME_TEXT] == "Klass::Klass"
	assert sym[p.SYM_NAME_KIND] == ComponentKind.CONSTRUCTOR
	assert sym[p.SYM_NAME][-1] == (ComponentKind.CONSTRUCTOR, "Klass", None, None, None, ())
	assert sym[p.SYM_FUNCTION] == function(None, (INT,))
	assert sym[p.SYM_MEMBER] == MemberKind.INSTANCE


def test_templated_constructor():
	sym = structured("??$?0H@S@@QEAA@H@Z")
	assert sym[p.SYM_NAME_TEXT] == "S::S<int>"
	assert sym[p.SYM_NAME][-1] == (ComponentKind.CONSTRUCTOR, "S<int>", "S", (INT,), None, ())
	assert sym[p.SYM_FUNCTION][p.FN_RETURN] is None


def test_destructor():
	sym = structured("??1Klass@@UEAA@XZ")
	assert sym[p.SYM_NAME_KIND] == ComponentKind.DESTRUCTOR
	assert sym[p.SYM_NAME][-1][p.COMP_TEXT] == "~Klass"
	assert sym[p.SYM_MEMBER] == MemberKind.VIRTUAL
	assert sym[p.SYM_FUNCTION] == function(None, ())


def test_deleting_destructors():
	scalar = structured("??_GKlass@@UEAAPEAXI@Z")
	assert scalar[p.SYM_NAME_KIND] == ComponentKind.SCALAR_DELETING_DESTRUCTOR
	vector = structured("??_EKlass@@UEAAPEAXI@Z")
	assert vector[p.SYM_NAME_KIND] == ComponentKind.VECTOR_DELETING_DESTRUCTOR
	void_ptr = (TypeKind.POINTER, 0, VOID)
	for sym in (scalar, vector):
		assert sym[p.SYM_FUNCTION] == function(void_ptr, ((TypeKind.BUILTIN, 0, "unsigned int"),))
		assert sym[p.SYM_NAME][0] == identifier("Klass")


def test_adjustor_thunk():
	sym = structured("?f@C@@W7EAAXXZ")
	assert sym[p.SYM_KIND] == SymbolKind.ADJUSTOR_THUNK
	assert sym[p.SYM_NAME_TEXT] == "C::f"
	assert sym[p.SYM_MEMBER] == MemberKind.VIRTUAL
	assert sym[p.SYM_FUNCTION] == function(VOID, ())
	assert sym[p.SYM_THUNK] == (8, None, None, None, None, None, None, None, None)


def test_vtordisp_thunks():
	sym = structured("?f@C@@$4PPPPPPPM@A@EAAXXZ")
	assert sym[p.SYM_KIND] == SymbolKind.VTORDISP_THUNK
	assert sym[p.SYM_THUNK][p.THUNK_VTORDISP_OFFSET] == -4
	assert sym[p.SYM_THUNK][p.THUNK_STATIC_OFFSET] == 0
	sym = structured("?f@C@@$R4A@7PPPPPPPM@A@EAAXXZ")
	assert sym[p.SYM_KIND] == SymbolKind.VTORDISPEX_THUNK
	assert sym[p.SYM_THUNK][:5] == (0, -4, 0, 8, None)


def test_vcall_thunk():
	sym = structured("??_9Base@@$BA@AA")
	assert sym[p.SYM_KIND] == SymbolKind.VCALL_THUNK
	assert sym[p.SYM_NAME_KIND] == ComponentKind.VCALL_THUNK
	assert sym[p.SYM_THUNK][p.THUNK_VTABLE_OFFSET] == 0
	assert sym[p.SYM_FUNCTION] == function(None, (), flags=FunctionFlag.NO_PARAMETER_LIST)


def test_local_scope_lambda():
	sym = structured("??R<lambda_1>@?0??f@@YAXXZ@QEBAHH@Z")
	assert sym[p.SYM_NAME] == (
		(ComponentKind.LOCAL_SCOPE, "`void __cdecl f(void)'::`1'", None, None, None, ()),
		(ComponentKind.LAMBDA, "<lambda_1>", None, None, None, ()),
		(ComponentKind.OPERATOR, "operator()", None, None, None, ()),
	)
	assert sym[p.SYM_FUNCTION] == function(INT, (INT,), this_quals=Qualifier.CONST)


def test_function_pointer_parameter():
	sym = structured("?f@@YAXP6AHH@Z@Z")
	assert sym[p.SYM_FUNCTION][p.FN_PARAMS] == ((TypeKind.POINTER, 0, function(INT, (INT,))),)


def test_member_pointers():
	klass = (TypeKind.NAMED, 0, "C", TagKind.NONE, (identifier("C"),))
	sym = structured("?f@@YAXP8C@@AEXH@Z@Z")
	method = function(VOID, (INT,), cc=CallingConvention.THISCALL)
	assert sym[p.SYM_FUNCTION][p.FN_PARAMS] == ((TypeKind.MEMBER_POINTER, 0, method, klass),)
	sym = structured("?f@@YAXPQC@@H@Z")
	assert sym[p.SYM_FUNCTION][p.FN_PARAMS] == ((TypeKind.MEMBER_POINTER, 0, INT, klass),)


def test_variadic():
	sym = structured("?printf@@YAHPBDZZ")
	fn = sym[p.SYM_FUNCTION]
	assert fn[p.FN_VARIADIC] is True
	assert len(fn[p.FN_PARAMS]) == 1


def test_conversion_operator():
	sym = structured("??BKlass@@QEAAHXZ")
	assert sym[p.SYM_NAME_KIND] == ComponentKind.CONVERSION_OPERATOR
	assert sym[p.SYM_NAME][-1] == (ComponentKind.CONVERSION_OPERATOR, "operator int", None, None, INT, ())


def test_auto_return():
	sym = structured("?f@@YA?A_PXZ")
	assert sym[p.SYM_FUNCTION][p.FN_RETURN] == (TypeKind.BUILTIN, 0, "auto")


def test_data_symbols():
	sym = structured("?count@Widget@@2HA")
	assert sym[p.SYM_KIND] == SymbolKind.DATA
	assert sym[p.SYM_FUNCTION] is None
	assert sym[p.SYM_TYPE] == INT
	assert sym[p.SYM_MEMBER] == MemberKind.STATIC
	assert sym[p.SYM_ACCESS] == Access.PUBLIC
	sym = structured("?x@?1??f@@YAXXZ@4HA")
	assert sym[p.SYM_MEMBER] == MemberKind.NON_MEMBER
	assert sym[p.SYM_NAME][0][p.COMP_KIND] == ComponentKind.LOCAL_SCOPE


def test_named_types_and_back_references():
	sym = structured("??$f@V?$A@H@@V1@@@YAXV?$A@H@@0@Z")
	a_int = (
		TypeKind.NAMED,
		0,
		"A<int>",
		TagKind.CLASS,
		((ComponentKind.IDENTIFIER, "A<int>", "A", (INT,), None, ()),),
	)
	assert sym[p.SYM_NAME][-1] == (
		ComponentKind.IDENTIFIER,
		"f<class A<int>, class A<int>>",
		"f",
		(a_int, a_int),
		None,
		(),
	)
	assert sym[p.SYM_FUNCTION][p.FN_PARAMS] == (a_int, a_int)


def test_template_arguments_that_are_not_types():
	sym = structured("??$f@$0A@$1?x@@3HA@@YAXXZ")
	assert sym[p.SYM_NAME][-1][p.COMP_TEMPLATE_ARGS] == (
		(TypeKind.INTEGER, 0, "0", 0),
		(TypeKind.OTHER, 0, "&int x"),
	)


def test_arrays_and_qualifiers():
	sym = structured("?f@@YAXQAY02H@Z")
	array = (TypeKind.ARRAY, 0, INT, 3)
	assert sym[p.SYM_FUNCTION][p.FN_PARAMS] == ((TypeKind.POINTER, Qualifier.CONST, array),)
	sym = structured("?f@@YAXPIFAH@Z")
	assert sym[p.SYM_FUNCTION][p.FN_PARAMS][0][p.TYPE_QUALS] == Qualifier.RESTRICT | Qualifier.UNALIGNED


def test_ref_qualifiers():
	assert structured("?f@C@@QEGAAXXZ")[p.SYM_FUNCTION][p.FN_REF_QUALIFIER] == RefQualifier.LVALUE
	assert structured("?f@C@@QEHAAXXZ")[p.SYM_FUNCTION][p.FN_REF_QUALIFIER] == RefQualifier.RVALUE


def test_calling_conventions():
	for code, cc in (("A", "CDECL"), ("G", "STDCALL"), ("I", "FASTCALL"), ("Q", "VECTORCALL")):
		sym = structured(f"?f@@Y{code}XXZ")
		assert sym[p.SYM_FUNCTION][p.FN_CALLING_CONVENTION] == CallingConvention[cc]
		keyword = p.CALLING_CONVENTION_KEYWORDS[CallingConvention[cc]]
		assert sym[p.SYM_TEXT] == f"void {keyword} f(void)"


def test_vftable_and_rtti():
	sym = structured("??_7Klass@@6B@")
	assert sym[p.SYM_KIND] == SymbolKind.VTABLE
	assert sym[p.SYM_NAME_KIND] == ComponentKind.SPECIAL
	assert sym[p.SYM_FUNCTION] is None
	klass = (TypeKind.NAMED, 0, "except", TagKind.CLASS, (identifier("except"),))
	sym = structured("??_R0?AVexcept@@@8")
	assert sym[p.SYM_KIND] == SymbolKind.TYPEINFO
	assert sym[p.SYM_TYPE] == klass
	sym = structured(".?AVexcept@@")
	assert sym[p.SYM_KIND] == SymbolKind.TYPEINFO_NAME
	assert sym[p.SYM_TYPE] == klass


def test_string_literal():
	sym = structured("??_C@_02PCEFGMJL@hi?$AA@")
	assert sym[p.SYM_KIND] == SymbolKind.STRING_LITERAL
	assert sym[p.SYM_NAME] == ()
	assert sym[p.SYM_NAME_TEXT] is None


def test_dynamic_initializer():
	sym = structured("??__Ex@@YAXXZ")
	assert sym[p.SYM_KIND] == SymbolKind.FUNCTION
	assert sym[p.SYM_NAME_KIND] == ComponentKind.DYNAMIC_INITIALIZER
