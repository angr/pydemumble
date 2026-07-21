# Swift mangling cases.
#
# Core cases ported from demumble's demumble_test.py; edge cases added on top.

import pydemumble


def test_swift_old_mangling():
	assert pydemumble.demangle("_TtP3foo3bar_") == "foo.bar"


def test_swift_old_mangling_class():
	assert pydemumble.demangle("_TtC3foo3Bar") == "foo.Bar"


def test_swift_old_mangling_method():
	assert pydemumble.demangle("_TFC3foo3bar3bazfT_T_") == "foo.bar.baz() -> ()"


def test_swift_new_mangling():
	assert pydemumble.demangle("$sSS5countSivg") == \
		"Swift.String.count.getter : Swift.Int"


def test_swift_new_mangling_function():
	assert pydemumble.demangle("$s4main3fooyyF") == "main.foo() -> ()"


def test_swift_new_mangling_method():
	assert pydemumble.demangle("$s4main5HelloC5greetyyF") == "main.Hello.greet() -> ()"


def test_swift_new_mangling_getter():
	assert pydemumble.demangle("$s4main5HelloC4nameSSvg") == \
		"main.Hello.name.getter : Swift.String"


def test_swift_new_mangling_initializer():
	assert pydemumble.demangle("$s3foo3BarCACycfc") == "foo.Bar.init() -> foo.Bar"


def test_swift_new_mangling_array_type():
	assert pydemumble.demangle("$sSaySiG") == "[Swift.Int]"


def test_swift_new_mangling_optional_type():
	assert pydemumble.demangle("$sSiSg") == "Swift.Int?"


def test_swift_new_mangling_dictionary_type():
	assert pydemumble.demangle("$sSDySSSiG") == "[Swift.String : Swift.Int]"


def test_swift_4_prefix_unsupported():
	# The Swift 4 "_T0" prefix is not supported by demumble.
	assert pydemumble.demangle("_T03foo3barSiv") == ""


def test_swift_bare_prefixes_rejected():
	for raw in ("$s", "_T", "$"):
		assert pydemumble.demangle(raw) == ""
