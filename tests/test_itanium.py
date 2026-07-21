# Itanium C++ ABI mangling cases.
#
# Core cases ported from demumble's demumble_test.py; edge cases added on top.
# demumble is a command-line tool; pydemumble exposes a single demangle()
# function, so only the "symbol -> demangled string" cases apply.

import pydemumble


def test_itanium_function():
	assert pydemumble.demangle("_Z4funcPci") == "func(char*, int)"


def test_itanium_void_function_f():
	assert pydemumble.demangle("_Z1fv") == "f()"


def test_itanium_void_function_g():
	assert pydemumble.demangle("_Z1gv") == "g()"


def test_itanium_destructor():
	assert pydemumble.demangle("_ZN2zx7channelD4Ev") == "zx::channel::~channel()"


def test_itanium_lambda():
	assert pydemumble.demangle("_ZZ3fooiENK3$_0clEi") == \
		"foo(int)::$_0::operator()(int) const"


def test_itanium_operator_new():
	# leading-underscore (macOS) form
	assert pydemumble.demangle("__Znwi") == "operator new(int)"


def test_itanium_bare_type():
	assert pydemumble.demangle("Pi") == "int*"


def test_itanium_block_invoke():
	assert pydemumble.demangle("___Z10blocksNRVOv_block_invoke") == \
		"invocation function for block in blocksNRVO()"


def test_itanium_template_class_method():
	assert pydemumble.demangle("_ZNSt6vectorIiSaIiEE9push_backERKi") == \
		"std::vector<int, std::allocator<int>>::push_back(int const&)"


def test_itanium_const_member_function():
	assert pydemumble.demangle("_ZNKSt6vectorIiSaIiEE4sizeEv") == \
		"std::vector<int, std::allocator<int>>::size() const"


def test_itanium_free_operator_plus():
	assert pydemumble.demangle("_ZplRK1XS1_") == "operator+(X const&, X const&)"


def test_itanium_operator_delete():
	assert pydemumble.demangle("_ZdlPv") == "operator delete(void*)"


def test_itanium_operator_new_array_nothrow():
	assert pydemumble.demangle("_ZnamRKSt9nothrow_t") == \
		"operator new[](unsigned long, std::nothrow_t const&)"


def test_itanium_conversion_operator():
	assert pydemumble.demangle("_ZN1XcviEv") == "X::operator int()"


def test_itanium_operator_index():
	assert pydemumble.demangle("_ZN1XixEi") == "X::operator[](int)"


def test_itanium_ostream_shift_operator():
	assert pydemumble.demangle("_ZNSolsEi") == "std::ostream::operator<<(int)"


def test_itanium_vtable():
	assert pydemumble.demangle("_ZTV1X") == "vtable for X"


def test_itanium_typeinfo():
	assert pydemumble.demangle("_ZTI1X") == "typeinfo for X"


def test_itanium_typeinfo_name():
	assert pydemumble.demangle("_ZTS1X") == "typeinfo name for X"


def test_itanium_vtt():
	assert pydemumble.demangle("_ZTT1X") == "VTT for X"


def test_itanium_guard_variable():
	assert pydemumble.demangle("_ZGVZ1fvE1x") == "guard variable for f()::x"


def test_itanium_non_virtual_thunk():
	assert pydemumble.demangle("_ZThn8_N1C1fEv") == "non-virtual thunk to C::f()"


def test_itanium_virtual_thunk():
	assert pydemumble.demangle("_ZTv0_n24_N1B1fEv") == "virtual thunk to B::f()"


def test_itanium_non_type_template_parameter():
	assert pydemumble.demangle("_Z3fooILi5EEvv") == "void foo<5>()"


def test_itanium_template_parameter_pack():
	assert pydemumble.demangle("_Z1fIJiiEEvDpT_") == "void f<int, int>(int, int)"


def test_itanium_anonymous_namespace():
	assert pydemumble.demangle("_ZN12_GLOBAL__N_14testEv") == \
		"(anonymous namespace)::test()"


def test_itanium_unnamed_type():
	assert pydemumble.demangle("_ZN1AUt_E") == "A::'unnamed'"


def test_itanium_static_local_in_member_function():
	assert pydemumble.demangle("_ZZN1A1fEiE1x") == "A::f(int)::x"


def test_itanium_static_local_in_main():
	assert pydemumble.demangle("_ZZ4mainE1x") == "main::x"


def test_itanium_internal_linkage_function():
	assert pydemumble.demangle("_ZL11static_func") == "static_func"


def test_itanium_constructor_variants_demangle_identically():
	# C1 (complete object) and C2 (base object) constructors
	assert pydemumble.demangle("_ZN1AC1Ev") == "A::A()"
	assert pydemumble.demangle("_ZN1AC2Ev") == "A::A()"


def test_itanium_destructor_variants_demangle_identically():
	# D0 (deleting) and D1 (complete object) destructors
	assert pydemumble.demangle("_ZN1AD0Ev") == "A::~A()"
	assert pydemumble.demangle("_ZN1AD1Ev") == "A::~A()"


def test_itanium_rvalue_reference_parameter():
	assert pydemumble.demangle("_ZN1X1fEOi") == "X::f(int&&)"


def test_itanium_function_pointer_parameter():
	assert pydemumble.demangle("_Z4funcPFivE") == "func(int (*)())"


def test_itanium_global_std_object():
	assert pydemumble.demangle("_ZSt4cout") == "std::cout"


def test_itanium_libcxx_inline_namespace():
	assert pydemumble.demangle("_ZNSt3__16vectorIiNS_9allocatorIiEEE9push_backERKi") == \
		"std::__1::vector<int, std::__1::allocator<int>>::push_back(int const&)"


def test_itanium_libstdcxx_cxx11_namespace():
	assert pydemumble.demangle(
		"_ZN9__gnu_cxx17__normal_iteratorIPKcNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEEEEC1ERKS2_"
	) == (
		"__gnu_cxx::__normal_iterator<char const*, std::__cxx11::basic_string<char, "
		"std::char_traits<char>, std::allocator<char>>>::__normal_iterator(char const* const&)"
	)


def test_itanium_std_string_abbreviation():
	assert pydemumble.demangle("_ZNSs6appendEPKc") == "std::string::append(char const*)"


def test_itanium_tls_wrapper_unsupported():
	# TLS wrapper functions (_ZTW) are not supported by demumble's demangler.
	assert pydemumble.demangle("_ZTW5tlsvar") == ""


def test_itanium_truncated_inputs_rejected():
	for raw in ("_Z", "_Z1", "_ZN", "_ZZZZ"):
		assert pydemumble.demangle(raw) == ""


def test_itanium_trailing_garbage_rejected():
	# Unlike Rust legacy, Itanium symbols with trailing garbage do not demangle.
	assert pydemumble.demangle("_Z1fv_extra") == ""
