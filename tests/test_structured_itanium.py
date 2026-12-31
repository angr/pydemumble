# demangle_structured() on Itanium C++ names.

import pydemumble as p
from pydemumble import (
	CallingConvention,
	ComponentKind,
	MemberKind,
	Qualifier,
	RefQualifier,
	Scheme,
	SymbolKind,
	TagKind,
	TypeKind,
)

INT = (TypeKind.BUILTIN, 0, "int")
CHAR = (TypeKind.BUILTIN, 0, "char")
VOID = (TypeKind.BUILTIN, 0, "void")
STD = (ComponentKind.IDENTIFIER, "std", None, None, None, ())


def structured(name):
	sym = p.demangle_structured(name)
	assert sym is not None
	assert len(sym) == 12
	assert sym[p.SYM_TEXT] == p.demangle(name)
	assert sym[p.SYM_SCHEME] == Scheme.ITANIUM
	return sym


def identifier(text):
	return (ComponentKind.IDENTIFIER, text, None, None, None, ())


def named(text, *components, quals=0):
	return (TypeKind.NAMED, quals, text, TagKind.NONE, components)


def function(ret, params, variadic=False, this_quals=0, ref=RefQualifier.NONE):
	return (TypeKind.FUNCTION, 0, ret, params, CallingConvention.NONE, variadic, this_quals, ref, 0)


def test_member_with_cv_qualifier():
	sym = structured("_ZNK3foo3barEPKc")
	assert sym[p.SYM_KIND] == SymbolKind.FUNCTION
	assert sym[p.SYM_NAME_TEXT] == "foo::bar"
	assert sym[p.SYM_NAME] == (identifier("foo"), identifier("bar"))
	char_ptr = (TypeKind.POINTER, 0, (TypeKind.BUILTIN, Qualifier.CONST, "char"))
	assert sym[p.SYM_FUNCTION] == function(None, (char_ptr,), this_quals=Qualifier.CONST)
	assert sym[p.SYM_MEMBER] == MemberKind.INSTANCE
	assert sym[p.SYM_NAME_KIND] == ComponentKind.IDENTIFIER
	assert sym[p.SYM_THUNK] is None
	assert sym[p.SYM_CLONE_SUFFIX] is None


def test_member_kinds():
	assert structured("_Z1fv")[p.SYM_MEMBER] == MemberKind.NON_MEMBER
	assert structured("_ZN1A1fEv")[p.SYM_MEMBER] == MemberKind.UNKNOWN
	assert structured("_ZNV1A1fEv")[p.SYM_FUNCTION][p.FN_THIS_QUALS] == Qualifier.VOLATILE
	sym = structured("_ZNKR1A1fEv")
	assert sym[p.SYM_FUNCTION][p.FN_REF_QUALIFIER] == RefQualifier.LVALUE
	assert sym[p.SYM_MEMBER] == MemberKind.INSTANCE
	assert structured("_ZNO1A1fEv")[p.SYM_FUNCTION][p.FN_REF_QUALIFIER] == RefQualifier.RVALUE


def test_template_with_return_type():
	sym = structured("_Z3maxIiET_S0_S0_")
	assert sym[p.SYM_NAME] == ((ComponentKind.IDENTIFIER, "max<int>", "max", (INT,), None, ()),)
	assert sym[p.SYM_FUNCTION] == function(INT, (INT, INT))
	sym = structured("_ZN1AIiE1fIcEEvT_")
	assert sym[p.SYM_NAME] == (
		(ComponentKind.IDENTIFIER, "A<int>", "A", (INT,), None, ()),
		(ComponentKind.IDENTIFIER, "f<char>", "f", (CHAR,), None, ()),
	)
	assert sym[p.SYM_FUNCTION] == function(VOID, (CHAR,))


def test_parameter_pack():
	sym = structured("_Z1fIJidEEvDpT_")
	double = (TypeKind.BUILTIN, 0, "double")
	assert sym[p.SYM_NAME][0][p.COMP_TEMPLATE_ARGS] == (INT, double)
	assert sym[p.SYM_FUNCTION][p.FN_PARAMS] == (INT, double)


def test_constructor_variants():
	for variant in (1, 2, 5):
		sym = structured(f"_ZN1AC{variant}Ei")
		assert sym[p.SYM_NAME_TEXT] == "A::A"
		assert sym[p.SYM_NAME_KIND] == ComponentKind.CONSTRUCTOR
		assert sym[p.SYM_NAME][-1] == (ComponentKind.CONSTRUCTOR, "A", None, None, variant, ())
		assert sym[p.SYM_FUNCTION] == function(None, (INT,))
		assert sym[p.SYM_MEMBER] == MemberKind.INSTANCE


def test_templated_constructor():
	sym = structured("_ZN1AC1IiEET_")
	assert sym[p.SYM_NAME][-1] == (ComponentKind.CONSTRUCTOR, "A<int>", "A", (INT,), 1, ())


def test_destructor_variants():
	for variant, kind in ((0, ComponentKind.DELETING_DESTRUCTOR), (1, ComponentKind.DESTRUCTOR), (2, ComponentKind.DESTRUCTOR)):
		sym = structured(f"_ZN1AD{variant}Ev")
		assert sym[p.SYM_NAME_TEXT] == "A::~A"
		assert sym[p.SYM_NAME_KIND] == kind
		assert sym[p.SYM_NAME][-1] == (kind, "~A", None, None, variant, ())
		assert sym[p.SYM_FUNCTION] == function(None, ())


def test_non_virtual_thunk():
	sym = structured("_ZThn8_N1B1fEv")
	assert sym[p.SYM_KIND] == SymbolKind.NON_VIRTUAL_THUNK
	assert sym[p.SYM_NAME_TEXT] == "B::f"
	assert sym[p.SYM_MEMBER] == MemberKind.VIRTUAL
	assert sym[p.SYM_FUNCTION] == function(None, ())
	assert sym[p.SYM_THUNK] == (None, None, None, None, None, -8, None, None, None)


def test_virtual_thunk():
	sym = structured("_ZTv0_n24_N1B1fEv")
	assert sym[p.SYM_KIND] == SymbolKind.VIRTUAL_THUNK
	assert sym[p.SYM_THUNK][p.THUNK_THIS_ADJUSTMENT] == 0
	assert sym[p.SYM_THUNK][p.THUNK_VCALL_OFFSET] == -24


def test_covariant_thunk():
	sym = structured("_ZTch0_h8_N1B1fEv")
	assert sym[p.SYM_KIND] == SymbolKind.COVARIANT_THUNK
	assert sym[p.SYM_THUNK][p.THUNK_THIS_ADJUSTMENT] == 0
	assert sym[p.SYM_THUNK][p.THUNK_RETURN_ADJUSTMENT] == 8


def test_lambda():
	sym = structured("_ZZ4mainENKUliE_clEi")
	assert sym[p.SYM_NAME] == (
		(ComponentKind.LOCAL_SCOPE, "main", None, None, None, ()),
		(ComponentKind.LAMBDA, "'lambda'(int)", None, None, (INT,), ()),
		(ComponentKind.OPERATOR, "operator()", None, None, None, ()),
	)
	assert sym[p.SYM_FUNCTION] == function(None, (INT,), this_quals=Qualifier.CONST)
	assert sym[p.SYM_MEMBER] == MemberKind.INSTANCE


def test_anonymous_namespace():
	sym = structured("_ZN12_GLOBAL__N_11fEv")
	assert sym[p.SYM_NAME] == (
		(ComponentKind.ANONYMOUS_NAMESPACE, "(anonymous namespace)", None, None, None, ()),
		identifier("f"),
	)


def test_abi_tag():
	sym = structured("_Z1fB5cxx11v")
	assert sym[p.SYM_NAME] == ((ComponentKind.IDENTIFIER, "f[abi:cxx11]", "f", None, None, ("cxx11",)),)
	sym = structured("_ZN1A1fB3tagIiEEvT_")
	assert sym[p.SYM_NAME][-1] == (ComponentKind.IDENTIFIER, "f[abi:tag]<int>", "f", (INT,), None, ("tag",))


def test_clone_suffixes():
	for suffix in (".cold", ".isra.0", ".constprop.0.isra.1", ".part.3", ".lto_priv.0"):
		sym = structured("_Z3fooi" + suffix)
		assert sym[p.SYM_CLONE_SUFFIX] == suffix
		assert sym[p.SYM_NAME_TEXT] == "foo"
		assert sym[p.SYM_FUNCTION] == function(None, (INT,))


def test_vtable_and_typeinfo():
	klass = named("A", identifier("A"))
	for code, kind in (
		("TV", SymbolKind.VTABLE),
		("TT", SymbolKind.VTT),
		("TI", SymbolKind.TYPEINFO),
		("TS", SymbolKind.TYPEINFO_NAME),
	):
		sym = structured(f"_Z{code}1A")
		assert sym[p.SYM_KIND] == kind
		assert sym[p.SYM_TYPE] == klass
		assert sym[p.SYM_NAME] == ()
		assert sym[p.SYM_NAME_TEXT] is None
		assert sym[p.SYM_FUNCTION] is None
	assert structured("_ZTC1B0_1A")[p.SYM_KIND] == SymbolKind.CONSTRUCTION_VTABLE


def test_guard_variable():
	sym = structured("_ZGVZ1fvE1x")
	assert sym[p.SYM_KIND] == SymbolKind.GUARD_VARIABLE
	assert sym[p.SYM_NAME_TEXT] == "f()::x"
	assert sym[p.SYM_NAME] == ((ComponentKind.LOCAL_SCOPE, "f()", None, None, None, ()), identifier("x"))


def test_other_special_names():
	assert structured("_ZTW1x")[p.SYM_KIND] == SymbolKind.TLS_WRAPPER
	assert structured("_ZTH1x")[p.SYM_KIND] == SymbolKind.TLS_INIT
	assert structured("_ZGR1x_")[p.SYM_KIND] == SymbolKind.REFERENCE_TEMPORARY


def test_data_and_bare_type():
	sym = structured("_ZN1A1xE")
	assert sym[p.SYM_KIND] == SymbolKind.DATA
	assert sym[p.SYM_FUNCTION] is None
	sym = structured("Pi")
	assert sym[p.SYM_KIND] == SymbolKind.TYPE
	assert sym[p.SYM_TYPE] == (TypeKind.POINTER, 0, INT)


def test_std_substitutions():
	allocator = named(
		"std::allocator<int>",
		STD,
		(ComponentKind.STD_SUBSTITUTION, "allocator<int>", "allocator", (INT,), None, ()),
	)
	sym = structured("_ZNSt6vectorIiSaIiEE9push_backERKi")
	assert sym[p.SYM_NAME] == (
		STD,
		(ComponentKind.IDENTIFIER, "vector<int, std::allocator<int>>", "vector", (INT, allocator), None, ()),
		identifier("push_back"),
	)
	int_ref = (TypeKind.LVALUE_REFERENCE, 0, (TypeKind.BUILTIN, Qualifier.CONST, "int"))
	assert sym[p.SYM_FUNCTION][p.FN_PARAMS] == (int_ref,)

	string = named("std::string", STD, (ComponentKind.STD_SUBSTITUTION, "string", None, None, None, ()))
	assert structured("_Z1fSs")[p.SYM_FUNCTION][p.FN_PARAMS] == (string,)

	sym = structured("_ZNSsC1EPKc")
	text = "basic_string<char, std::char_traits<char>, std::allocator<char>>"
	assert sym[p.SYM_NAME] == (
		STD,
		(ComponentKind.STD_SUBSTITUTION, text, "basic_string", None, None, ()),
		(ComponentKind.CONSTRUCTOR, "basic_string", None, None, 1, ()),
	)


def test_back_references():
	sym = structured("_ZN1A1fEPS_RKS_")
	assert sym[p.SYM_FUNCTION][p.FN_PARAMS] == (
		(TypeKind.POINTER, 0, named("A", identifier("A"))),
		(TypeKind.LVALUE_REFERENCE, 0, named("A", identifier("A"), quals=Qualifier.CONST)),
	)


def test_conversion_operator():
	sym = structured("_ZN1AcviEv")
	assert sym[p.SYM_NAME_KIND] == ComponentKind.CONVERSION_OPERATOR
	assert sym[p.SYM_NAME][-1] == (ComponentKind.CONVERSION_OPERATOR, "operator int", None, None, INT, ())
	assert sym[p.SYM_MEMBER] == MemberKind.INSTANCE


def test_operators():
	assert structured("_ZN1AplERKS_")[p.SYM_NAME_KIND] == ComponentKind.OPERATOR
	assert structured("_Zli2_wPKcm")[p.SYM_NAME_KIND] == ComponentKind.LITERAL_OPERATOR


def test_variadic():
	fn = structured("_Z1fiz")[p.SYM_FUNCTION]
	assert fn[p.FN_VARIADIC] is True
	assert fn[p.FN_PARAMS] == (INT,)


def test_function_and_member_pointers():
	callee = function(INT, ())
	assert structured("_Z1fPFivE")[p.SYM_FUNCTION][p.FN_PARAMS] == ((TypeKind.POINTER, 0, callee),)
	klass = named("A", identifier("A"))
	assert structured("_Z1fM1AFivE")[p.SYM_FUNCTION][p.FN_PARAMS] == ((TypeKind.MEMBER_POINTER, 0, callee, klass),)


def test_array_reference():
	sym = structured("_Z1fRA3_i")
	assert sym[p.SYM_FUNCTION][p.FN_PARAMS] == ((TypeKind.LVALUE_REFERENCE, 0, (TypeKind.ARRAY, 0, INT, 3)),)


def test_builtin_spellings():
	sym = structured("_Z1fnoDnDF16_")
	assert [param[p.TYPE_TEXT] for param in sym[p.SYM_FUNCTION][p.FN_PARAMS]] == [
		"__int128",
		"unsigned __int128",
		"std::nullptr_t",
		"_Float16",
	]
	assert all(param[p.TYPE_KIND] == TypeKind.BUILTIN for param in sym[p.SYM_FUNCTION][p.FN_PARAMS])


def test_vendor_types_are_text():
	sym = structured("_Z1fDv4_f")
	assert sym[p.SYM_FUNCTION][p.FN_PARAMS] == ((TypeKind.OTHER, 0, "float vector[4]"),)
