# Inputs that are not mangled names: demangle() returns an empty string.

import pydemumble


def test_single_char():
	assert pydemumble.demangle("a") == ""


def test_empty_string():
	assert pydemumble.demangle("") == ""


def test_plain_identifiers():
	for raw in ("main", "printf", "_main", "not_a_rust_symbol", "plain_c_symbol"):
		assert pydemumble.demangle(raw) == ""


def test_digits():
	assert pydemumble.demangle("123") == ""


def test_underscores():
	assert pydemumble.demangle("_") == ""
	assert pydemumble.demangle("__") == ""


def test_whitespace():
	assert pydemumble.demangle(" ") == ""
	assert pydemumble.demangle("\n") == ""


def test_non_ascii():
	assert pydemumble.demangle("héllo") == ""
	assert pydemumble.demangle("$s💥") == ""


def test_mangled_prefix_with_embedded_space():
	assert pydemumble.demangle("_Z1fv extra") == ""


def test_very_long_garbage_input():
	# Must not hang or crash on pathological input length.
	assert pydemumble.demangle("a" * 10000) == ""
