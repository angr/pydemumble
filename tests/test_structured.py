# The parts of demangle_structured() and demangle_structured_many() that do not depend on the mangling scheme.

import ast
import enum
import pathlib
import threading

import pytest

import pydemumble as p

CXX_NAMES = [
	"_Z4funcPci",
	"_ZN2zx7channelD4Ev",
	"_ZZ3fooiENK3$_0clEi",
	"_ZNSt3mapIiSsE4findERKi",
	"_ZN4llvm4yaml7yamlizeINSt3__16vectorINS2_12basic_stringIcNS2_11char_traitsIcEENS2_9allocatorIcEEEENS7_IS9_EEEEEEN"
	"S2_9enable_ifIXsr18has_SequenceTraitsIT_EE5valueEvE4typeERNS0_2IOERSD_b",
	"_ZTV1A",
	"_ZGVZ1fvE1x",
	"_Z3foov.cold",
	"?Fx_i@@YAHP6AHH@Z@Z",
	"??0Klass@@QEAA@XZ",
	"??_GKlass@@UEAAPEAXI@Z",
	"?f@C@@W7EAAXXZ",
	"??_7Klass@@6B@",
	"??_C@_02PCEFGMJL@hi?$AA@",
	"??$f@V?$A@H@@V1@@@YAXV?$A@H@@0@Z",
	".?AVNet@@",
]

NOT_CXX_NAMES = [
	# Rust legacy
	"_ZN3foo3bar17h05af221e174051e9E",
	"_ZN4core3fmt5Write9write_fmt17h8f6d4b0d1d1e2c7aE",
	# Rust v0
	"_RNvC6_123foo3bar",
	"_RNvNtCs1234_7mycrate3foo3bar",
	# Swift
	"$s4main5helloyyF",
	"_$s4main5helloyyF",
	"_TtP3foo3bar_",
	# Not mangled
	"printf",
	"main",
	"_start",
	"",
	"?",
	"_Z",
	"hello world",
	"\u00e9t\u00e9",
]


def test_text_is_equal_to_demangle():
	for name in CXX_NAMES:
		sym = p.demangle_structured(name)
		assert sym is not None, name
		assert sym[p.SYM_TEXT] == p.demangle(name)


def test_names_that_are_not_cxx():
	for name in NOT_CXX_NAMES:
		assert p.demangle_structured(name) is None, name


def test_batch_matches_single_calls():
	names = (CXX_NAMES + NOT_CXX_NAMES) * 40
	results = p.demangle_structured_many(names)
	assert type(results) is list
	assert results == [p.demangle_structured(name) for name in names]
	assert p.demangle_structured_many([]) == []
	assert p.demangle_structured_many(tuple(CXX_NAMES)) == results[: len(CXX_NAMES)]


def test_argument_types():
	with pytest.raises(TypeError):
		p.demangle_structured(b"_Z1fv")
	with pytest.raises(TypeError):
		p.demangle_structured(None)
	with pytest.raises(TypeError):
		p.demangle_structured_many(["_Z1fv", b"_Z1fv"])
	with pytest.raises(TypeError):
		p.demangle_structured_many(5)


def test_batch_from_threads():
	names = CXX_NAMES * 200
	expected = p.demangle_structured_many(names)
	results = [None] * 4

	def work(i):
		results[i] = p.demangle_structured_many(names)

	threads = [threading.Thread(target=work, args=(i,)) for i in range(len(results))]
	for thread in threads:
		thread.start()
	for thread in threads:
		thread.join()
	assert all(result == expected for result in results)


def check_tuple(value, depth=0):
	assert depth < 100
	assert type(value) in (tuple, int, str, bool, type(None))
	if type(value) is tuple:
		for item in value:
			check_tuple(item, depth + 1)


def test_results_are_plain_tuples():
	for name in CXX_NAMES:
		check_tuple(p.demangle_structured(name))


def test_deeply_nested_names():
	deep = [
		"?x@@3" + "PEA" * 100000 + "HEA",
		"?x@@3" + "PA" * 100000 + "HA",
		"_Z1f" + "P" * 100000 + "i",
		"_Z1f" + "PK" * 50000 + "i",
		"_Z1f" + "1AI" * 20000 + "i" + "E" * 20000,
		"_Z1f" + "PF" * 20000 + "v" + "vE" * 20000,
		"_Z1f" + "A1_" * 30000 + "i",
		"_Z1fI" + "Tt" * 30000 + "E",
		"_Z1fIXcv" + "L" * 30000 + "iE",
		"?f@@YAX" + "P6AX" * 2000 + "XZ" + "@Z" * 2000,
		"??$f@" + "V?$A@" * 3000 + "H" + "@@" * 3000 + "@@YAXXZ",
	]
	for name in deep:
		assert p.demangle_structured(name) is None
	assert p.demangle_structured_many(deep) == [None] * len(deep)


def test_moderately_nested_names():
	sym = p.demangle_structured("?x@@3" + "PEA" * 200 + "HEA")
	assert sym is not None
	t = sym[p.SYM_TYPE]
	for _ in range(200):
		assert t[p.TYPE_KIND] == p.TypeKind.POINTER
		t = t[p.TYPE_INNER]
	assert t == (p.TypeKind.BUILTIN, 0, "int")

	name = "_Z1f" + "P" * 300 + "i"
	sym = p.demangle_structured(name)
	assert sym is not None
	assert sym[p.SYM_TEXT] == p.demangle(name)


def test_names_with_exponential_output():
	def base36(n):
		digits = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ"
		return digits[n] if n < 36 else base36(n // 36) + digits[n % 36]

	# Each member pointer uses the previous member pointer twice
	name = "_Z1f1AMS_S_" + "".join(f"MS{base36(k)}_S{base36(k)}_" for k in range(60))
	assert p.demangle_structured(name) is None
	name = "_Z1fIJ" + "i" * 30 + "EEv" + "Dp" * 6 + "T_"
	assert p.demangle_structured(name) is None


def test_long_names():
	assert p.demangle_structured("?" + "a" * 100000 + "@@YAXXZ") is None
	assert p.demangle_structured("_Z" + "9aaaaaaaaa" * 100000 + "v") is None
	name = "_Z1000" + "a" * 1000 + "v"
	sym = p.demangle_structured(name)
	assert sym is not None
	assert sym[p.SYM_NAME_TEXT] == "a" * 1000


def test_garbage_names():
	for name in ("_Z\x00", "?\x00", "?f@@YAX\u00e9@Z", "_ZN1\u00e9Ev", "??_C@_0", "?f@@YAXP6AXXZ_E@Z", "_ZTc0_h8_N1B1fEv"):
		sym = p.demangle_structured(name)
		if sym is not None:
			assert sym[p.SYM_TEXT] == p.demangle(name)


def test_lone_surrogate():
	with pytest.raises(UnicodeEncodeError):
		p.demangle_structured("_Z1f\ud800")
	with pytest.raises(UnicodeEncodeError):
		p.demangle_structured_many(["_Z1fv", "_Z1f\ud800"])


def test_enums():
	assert p.STRUCTURED_SCHEMA_VERSION == 1
	assert issubclass(p.SymbolKind, enum.IntEnum)
	assert issubclass(p.Qualifier, enum.IntFlag)
	assert p.SymbolKind.FUNCTION == 1
	assert p.TypeKind.FUNCTION == 10
	assert p.Qualifier.CONST | p.Qualifier.VOLATILE == 3
	assert p.CALLING_CONVENTION_KEYWORDS[p.CallingConvention.THISCALL] == "__thiscall"
	assert p.TAG_KEYWORDS[p.TagKind.STRUCT] == "struct"


def stub_declarations():
	"""
	Read the enum members and the Literal constants from the stub file.
	"""
	stub = pathlib.Path(p.__file__).with_name("__init__.pyi")
	enums = {}
	constants = {}
	for node in ast.parse(stub.read_text()).body:
		if isinstance(node, ast.ClassDef):
			members = {}
			for item in node.body:
				if isinstance(item, ast.Assign):
					assert isinstance(item.targets[0], ast.Name) and isinstance(item.value, ast.Constant)
					members[item.targets[0].id] = item.value.value
			enums[node.name] = members
		elif isinstance(node, ast.AnnAssign) and isinstance(node.annotation, ast.Subscript):
			assert isinstance(node.target, ast.Name) and isinstance(node.annotation.value, ast.Name)
			if node.annotation.value.id == "Literal" and isinstance(node.annotation.slice, ast.Constant):
				constants[node.target.id] = node.annotation.slice.value
	return enums, constants


def test_stub_matches_module():
	enums, constants = stub_declarations()
	runtime_enums = {
		name: {member.name: member.value for member in value}
		for name, value in vars(p).items()
		if isinstance(value, type) and issubclass(value, (enum.IntEnum, enum.IntFlag))
	}
	assert enums == runtime_enums
	assert len(enums) == 11
	runtime_constants = {
		name: value
		for name, value in vars(p).items()
		if name.isupper() and type(value) is int and name != "STRUCTURED_SCHEMA_VERSION"
	}
	assert constants == runtime_constants
	assert len(constants) > 40
