# Rust legacy (pre-v0) mangling cases.
#
# Core cases ported from demumble's demumble_test.py; edge cases added on top.

import pydemumble


def test_rust_legacy_print():
	assert pydemumble.demangle("_ZN3std2io5stdio6_print17hc00c8cbe9793b80aE") == \
		"std::io::stdio::_print::hc00c8cbe9793b80a"


def test_rust_legacy_main():
	assert pydemumble.demangle("_ZN4main17h05444b57a54e5c13E") == \
		"main::h05444b57a54e5c13"


def test_rust_legacy_generic():
	assert pydemumble.demangle(
		"_ZN71_$LT$Test$u20$$u2b$$u20$$u27$static$u20$as$u20$foo..Bar$LT$Test$GT$$GT$3bar17h1234567890abcdefE"
	) == "<Test + 'static as foo::Bar<Test>>::bar::h1234567890abcdef"


def test_rust_legacy_closure():
	assert pydemumble.demangle("_ZN28_$u7b$$u7b$closure$u7d$$u7d$17h1234567890abcdefE") == \
		"{{closure}}::h1234567890abcdef"


def test_rust_legacy_ref():
	assert pydemumble.demangle("_ZN5$RF$x17h1234567890abcdefE") == \
		"&x::h1234567890abcdef"


def test_rust_legacy_no_hash_with_escapes():
	assert pydemumble.demangle("_ZN5$LT$x3fooE") == "<x::foo"


def test_rust_legacy_escapes():
	assert pydemumble.demangle("_ZN4$SP$17h1234567890abcdefE") == "@::h1234567890abcdef"
	assert pydemumble.demangle("_ZN4$BP$17h1234567890abcdefE") == "*::h1234567890abcdef"
	assert pydemumble.demangle("_ZN4$LP$17h1234567890abcdefE") == "(::h1234567890abcdef"
	assert pydemumble.demangle("_ZN4$RP$17h1234567890abcdefE") == ")::h1234567890abcdef"
	assert pydemumble.demangle("_ZN3$C$17h1234567890abcdefE") == ",::h1234567890abcdef"


def test_rust_legacy_unicode_escapes():
	assert pydemumble.demangle("_ZN16_$u7e$$u20$weird17h1234567890abcdefE") == \
		"~ weird::h1234567890abcdef"


def test_rust_legacy_consecutive_unicode_escapes():
	assert pydemumble.demangle("_ZN3str16_$u20$$u27$$u2b$17h1234567890abcdefE") == \
		"str:: '+::h1234567890abcdef"


def test_rust_legacy_unsupported_unicode_escape_rejected():
	# demumble only decodes the fixed escape set used by rustc; $u5b$ ("[")
	# is not among them, so the whole symbol is rejected.
	assert pydemumble.demangle("_ZN4$u5b$17h1234567890abcdefE") == ""


def test_rust_legacy_impl_block():
	assert pydemumble.demangle(
		"_ZN4core3num23_$LT$impl$u20$usize$GT$15overflowing_add17h1234567890abcdefE"
	) == "core::num::<impl usize>::overflowing_add::h1234567890abcdef"


def test_rust_legacy_angle_bracket_component():
	assert pydemumble.demangle("_ZN14_$LT$dummy$GT$17h1234567890abcdefE") == \
		"<dummy>::h1234567890abcdef"


def test_rust_legacy_dotdot_decodes_to_path_separator():
	assert pydemumble.demangle(
		"_ZN37_$LT$foo..Bar$u20$as$u20$baz..Qux$GT$4quux17h1234567890abcdefE"
	) == "<foo::Bar as baz::Qux>::quux::h1234567890abcdef"


def test_rust_legacy_dotdot_outside_brackets_rejected():
	# ".." is only valid inside escaped components; a bare path component
	# containing ".." is not a valid legacy symbol.
	assert pydemumble.demangle("_ZN2io3foo..bar17h1234567890abcdefE") == ""


def test_rust_legacy_uppercase_hash_rejected():
	# Hash suffixes are always lowercase hex; uppercase does not parse as a
	# legacy symbol (and does not parse as Itanium either).
	assert pydemumble.demangle("_ZN4main17hABCDEF0123456789AE") == ""


def test_rust_legacy_llvm_suffix_dropped():
	assert pydemumble.demangle("_ZN4main17h05444b57a54e5c13E.llvm.123") == \
		"main::h05444b57a54e5c13"


def test_rust_legacy_llvm_suffix_dropped_with_escapes():
	assert pydemumble.demangle(
		"_ZN3std2rt19lang_start_internal28_$u7b$$u7b$closure$u7d$$u7d$17hf421b6f6b8a4a2f4E"
		".llvm.9325873435131735662"
	) == "std::rt::lang_start_internal::{{closure}}::hf421b6f6b8a4a2f4"


def test_rust_legacy_cold_suffix_dropped():
	assert pydemumble.demangle("_ZN4main17h05444b57a54e5c13E.cold") == \
		"main::h05444b57a54e5c13"


def test_rust_legacy_part_suffix_dropped():
	assert pydemumble.demangle("_ZN4main17h05444b57a54e5c13E.part.0") == \
		"main::h05444b57a54e5c13"


def test_rust_legacy_numeric_suffix_dropped():
	assert pydemumble.demangle("_ZN4main17h05444b57a54e5c13E.0") == \
		"main::h05444b57a54e5c13"


def test_rust_legacy_missing_terminator_still_demangles():
	# The trailing "E" is not required by demumble's legacy parser.
	assert pydemumble.demangle("_ZN4main17h05444b57a54e5c13") == \
		"main::h05444b57a54e5c13"


def test_rust_legacy_trailing_garbage_still_demangles():
	assert pydemumble.demangle("_ZN4main17h05444b57a54e5c13Exyz") == \
		"main::h05444b57a54e5c13"


def test_rust_legacy_macos_underscore():
	assert pydemumble.demangle("__ZN4main17h05444b57a54e5c13E") == \
		"main::h05444b57a54e5c13"


def test_rust_legacy_plain_cpp_falls_to_itanium():
	# Plain C++ symbol must NOT match rust legacy; Itanium demangles it.
	assert pydemumble.demangle("_ZN3foo3barE") == "foo::bar"


def test_rust_legacy_hash_only_falls_to_itanium():
	# Single hash-only segment rejected by rust legacy, falls to Itanium.
	assert pydemumble.demangle("_ZN17h1234567890abcdefE") == "h1234567890abcdef"
