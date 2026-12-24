# Microsoft (MSVC) mangling cases.
#
# Core cases ported from demumble's demumble_test.py; edge cases added on top.

import pydemumble


def test_msvc_basic_string_operator_assign():
	assert pydemumble.demangle(
		"??4?$basic_string@DU?$char_traits@D@std@@V?$allocator@D@2@@std@@QAEAAV01@ABV01@@Z"
	) == (
		"public: class std::basic_string<char, struct std::char_traits<char>, "
		"class std::allocator<char>> & __thiscall std::basic_string<char, "
		"struct std::char_traits<char>, class std::allocator<char>>::operator="
		"(class std::basic_string<char, struct std::char_traits<char>, "
		"class std::allocator<char>> const &)"
	)


def test_msvc_function_pointer():
	assert pydemumble.demangle("?Fxi@@YAHP6AHH@Z@Z") == \
		"int __cdecl Fxi(int (__cdecl *)(int))"


def test_msvc_move_constructor():
	assert pydemumble.demangle("??0S@@QEAA@$$QEAU0@@Z") == \
		"public: __cdecl S::S(struct S &&)"


def test_msvc_string_literal():
	assert pydemumble.demangle("??_C@_02PCEFGMJL@hi?$AA@") == '"hi"'


def test_msvc_rtti():
	assert pydemumble.demangle(".?AVNet@@") == \
		"class Net `RTTI Type Descriptor Name'"


def test_msvc_rtti_type_descriptor():
	assert pydemumble.demangle("??_R0?AVexcept@@@8") == \
		"class except `RTTI Type Descriptor'"


def test_msvc_constructor():
	assert pydemumble.demangle("??0Klass@@QEAA@XZ") == \
		"public: __cdecl Klass::Klass(void)"


def test_msvc_destructor():
	assert pydemumble.demangle("??1Klass@@QEAA@XZ") == \
		"public: __cdecl Klass::~Klass(void)"


def test_msvc_vector_deleting_destructor():
	assert pydemumble.demangle("??_EKlass@@UEAAPEAXI@Z") == \
		"public: virtual void * __cdecl Klass::`vector deleting dtor'(unsigned int)"


def test_msvc_vftable():
	assert pydemumble.demangle("??_7Klass@@6B@") == "const Klass::`vftable'"


def test_msvc_typeinfo_vftable():
	assert pydemumble.demangle("??_7type_info@@6B@") == "const type_info::`vftable'"


def test_msvc_global_variable():
	assert pydemumble.demangle("?Value@@3HA") == "int Value"


def test_msvc_static_data_member():
	assert pydemumble.demangle("?count@Widget@@2HA") == \
		"public: static int Widget::count"


def test_msvc_anonymous_namespace():
	assert pydemumble.demangle("?x@?A@@3HA") == "int `anonymous namespace'::x"


def test_msvc_member_function():
	assert pydemumble.demangle("?func@MyClass@@QAEXH@Z") == \
		"public: void __thiscall MyClass::func(int)"


def test_msvc_free_function_pointer_arg():
	assert pydemumble.demangle("?fn@@YAXPEAH@Z") == "void __cdecl fn(int *)"


def test_msvc_template_function():
	assert pydemumble.demangle("??$templ@H@@YAXH@Z") == "void __cdecl templ<int>(int)"


def test_msvc_template_class_method():
	assert pydemumble.demangle("?push_back@?$vector@H@std@@QAEXABH@Z") == \
		"public: void __thiscall std::vector<int>::push_back(int const &)"


def test_msvc_operator_new():
	assert pydemumble.demangle("??2@YAPAXI@Z") == \
		"void * __cdecl operator new(unsigned int)"


def test_msvc_operator_new_array():
	assert pydemumble.demangle("??_U@YAPEAX_K@Z") == \
		"void * __cdecl operator new[](unsigned __int64)"


def test_msvc_operator_delete_array():
	assert pydemumble.demangle("??_V@YAXPEAX@Z") == \
		"void __cdecl operator delete[](void *)"


def test_msvc_conversion_operator():
	assert pydemumble.demangle("??BKlass@@QEAAHXZ") == \
		"public: int __cdecl Klass::operator int(void)"


def test_msvc_stream_shift_operator():
	assert pydemumble.demangle("??6@YAAAVostream@@AAV0@H@Z") == \
		"class ostream & __cdecl operator<<(class ostream &, int)"


def test_msvc_bare_question_marks_rejected():
	for raw in ("?", "??", "@@"):
		assert pydemumble.demangle(raw) == ""


def test_msvc_long_names():
	name = "?" + "a" * 16000 + "@@3HA"
	assert pydemumble.demangle(name) == "int " + "a" * 16000
	# MSVC does not emit names of this length, and the demangler of LLVM overflows the stack on some of them
	assert pydemumble.demangle("?" + "a" * 17000 + "@@3HA") == ""
	assert pydemumble.demangle("?x@@3" + "PEA" * 100000 + "HEA") == ""
	assert pydemumble.demangle("?f@@YAX" + "V?$A@" * 100000 + "H" + "@@" * 100000 + "@Z") == ""
