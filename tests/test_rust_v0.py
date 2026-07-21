# Rust v0 mangling cases.
#
# Core cases ported from demumble's demumble_test.py; edge cases added on top,
# including real symbols taken from rustc-built binaries.

import pydemumble


def test_rust_align_of():
	assert pydemumble.demangle("_RINvNtC3std3mem8align_ofdE") == \
		"std::mem::align_of::<f64>"


def test_rust_align_of_usize():
	assert pydemumble.demangle("_RINvNtC3std3mem8align_ofjE") == \
		"std::mem::align_of::<usize>"


def test_rust_nested():
	assert pydemumble.demangle("_RNvNvC5mylib3foo3bar") == "mylib::foo::bar"


def test_rust_v0_crate_with_hash_disambiguator():
	assert pydemumble.demangle("_RNvCs21hi0yVfW1J_4rand9rand_core") == \
		"rand::rand_core"


def test_rust_v0_leading_digit_identifier():
	# "_" prefix inside the identifier encodes a leading digit.
	assert pydemumble.demangle("_RNvC6_123foo3bar") == "123foo::bar"


def test_rust_v0_nested_closures():
	assert pydemumble.demangle("_RNCNCNgCs6DXkGYLW8lp_2cc5spawn00B5_") == \
		"cc::spawn::{closure#0}::{closure#0}"


def test_rust_v0_const_generic_int():
	assert pydemumble.demangle("_RMCs4fqI2P2rA04_13const_genericINtB0_8UnsignedKhb_E") == \
		"<const_generic::Unsigned<11>>"


def test_rust_v0_const_generic_bool():
	assert pydemumble.demangle("_RINvC4mine3funKb1_E") == "mine::fun::<true>"


def test_rust_v0_const_generic_char():
	assert pydemumble.demangle("_RINvC4mine3funKc63_E") == "mine::fun::<'c'>"


def test_rust_v0_trait_impl_with_backrefs():
	assert pydemumble.demangle("_RNvYNtC3foo3BarNtB2_5Trait3fun") == \
		"<foo::Bar as foo::Bar::Trait>::fun"


def test_rust_v0_dyn_trait_argument():
	assert pydemumble.demangle(
		"_RINvNtC4core3ptr13drop_in_placeDNtNtC5alloc5boxed3BoxEL_E"
	) == "core::ptr::drop_in_place::<dyn alloc::boxed::Box>"


def test_rust_v0_tuple_argument():
	assert pydemumble.demangle("_RINvC3lib3funTjjEE") == "lib::fun::<(usize, usize)>"


def test_rust_v0_slice_argument():
	assert pydemumble.demangle("_RINvC3lib3funSjE") == "lib::fun::<[usize]>"


def test_rust_v0_mutable_reference_argument():
	assert pydemumble.demangle("_RINvC3lib3funQjE") == "lib::fun::<&mut usize>"


def test_rust_v0_raw_pointer_argument():
	assert pydemumble.demangle("_RINvC3lib3funPjE") == "lib::fun::<*const usize>"


def test_rust_v0_never_type_argument():
	assert pydemumble.demangle("_RINvC3lib3funzE") == "lib::fun::<!>"


def test_rust_v0_vendor_suffix_rendered_in_parens():
	# Unlike legacy symbols (where ".llvm.N" is silently dropped), v0 symbols
	# keep vendor suffixes, rendered demumble-style in parentheses.
	assert pydemumble.demangle("_RNvC5mylib3foo.llvm.123") == "mylib::foo (.llvm.123)"


def test_rust_v0_real_static_with_numeric_suffix():
	# Real symbol from a rustc-built binary: a static split into pieces.
	assert pydemumble.demangle("_RNvNtNtCsjrHSEGnQ3l9_3std2io5stdio19OUTPUT_CAPTURE_USED.0") == \
		"std::io::stdio::OUTPUT_CAPTURE_USED (.0)"


def test_rust_v0_real_closure_argument():
	# Real symbol from a rustc-built binary.
	assert pydemumble.demangle(
		"_RINvNtCsgEmfK2I1SDS_4core3ptr13drop_in_placeNCNvNtNtCsjrHSEGnQ3l9_3std3sys9backtrace10__print_fmt0EBO_"
	) == "core::ptr::drop_in_place::<std::sys::backtrace::_print_fmt::{closure#0}>"


def test_rust_v0_real_never_type_and_closure():
	# Real symbol from a rustc-built binary; "z" encodes the never type "!".
	assert pydemumble.demangle(
		"_RINvNtNtCsjrHSEGnQ3l9_3std3sys9backtrace26___rust_end_short_backtraceNCNvNtB6_5alloc8rust_oom0zEB6_"
	) == "std::sys::backtrace::__rust_end_short_backtrace::<std::alloc::rust_oom::{closure#0}, !>"


def test_rust_v0_real_higher_ranked_fn_trait_object():
	# Real symbol from a rustc-built binary: dyn for<'a, 'b> Fn(...) with
	# associated type binding and auto trait bounds.
	assert pydemumble.demangle(
		"_RINvNtCsgEmfK2I1SDS_4core3ptr13drop_in_placeINtNtCslNYArtu3iFV_5alloc5boxed3BoxDG0_"
		"INtNtNtB4_3ops8function2FnTRL1_INtNtCsjrHSEGnQ3l9_3std5panic13PanicHookInfoL0_EEEp"
		"6OutputuNtNtB4_6marker4SyncNtB2N_4SendEL_EEB1T_"
	) == (
		"core::ptr::drop_in_place::<alloc::boxed::Box<dyn for<'a, 'b> "
		"core::ops::function::Fn<(&'a std::panic::PanicHookInfo<'b>,), Output = ()> "
		"+ core::marker::Sync + core::marker::Send>>"
	)


def test_rust_v0_malformed_symbols_rejected():
	for raw in ("_R", "_RNvC", "_RNvNtCs", "_RINvNtCs", "_RNvMC0", "_RNCNvC0",
				"_RBOJyX", "_RYFGWNDVJShTagBRvW3AVAcW6mVo7", "_RNvNvNvCs123_5crate4funca"):
		assert pydemumble.demangle(raw) == ""
