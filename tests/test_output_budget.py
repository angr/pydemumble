# Names whose demangled text is longer than 500,000 bytes, and names whose demangled text is exponentially longer
# than the mangled name. Each demangler must reject such a name quickly instead of using up the memory.

import threading
import time

import pydemumble as p

BASE36 = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ"
BASE62 = "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ"


def base36(n):
	return BASE36[n] if n < 36 else base36(n // 36) + BASE36[n % 36]


def base62(n):
	return BASE62[n] if n < 62 else base62(n // 62) + BASE62[n % 62]


def msvc_templates(depth, copies=3):
	# Each template names the previous template once in full and then by the back reference `V1@`
	arg = "H"
	for i in range(depth):
		inner = arg if i == 0 else "V" + arg + "@"
		arg = f"?${chr(65 + i % 26)}@{inner}" + ("V1@" * (copies - 1) if i else "") + "@"
	return "?f@@YAXV" + arg + "@@Z"


def msvc_parameters(depth):
	# Each function pointer takes the previous parameter twice, and each template argument holds such a list
	first = "P6AXHH@Z"
	doubling = "".join(f"P6AX{k}{k}@Z" for k in range(9))
	for _ in range(depth):
		first = "V?$T@P6AX" + first + doubling + "@Z@@"
	return "?f@@YAX" + first + doubling + "@Z"


def msvc_local_scope(depth):
	# A local variable of a function whose parameter is the type of msvc_templates()
	return "?x@?1??" + msvc_templates(depth)[1:] + "@4HA"


def itanium_member_pointers(count):
	# Each member pointer uses the previous member pointer twice
	return "_Z1f1AMS_S_" + "".join(f"MS{base36(k)}_S{base36(k)}_" for k in range(count))


def rust_tuples(count):
	# Each tuple holds the previous tuple twice by back references
	body = "INvC1a1f"
	start = len(body)
	body += "TmmE"
	for _ in range(count):
		ref = "B" + base62(start - 1) + "_"
		start = len(body)
		body += "T" + ref + ref + "E"
	return "_R" + body + "E"


def itanium_long_parameters(extra=""):
	# 127 parameters of a class type with a name of 3935 bytes. The demangled text has exactly 500,000 bytes.
	return "_Z1f3935" + "a" * 3935 + "S_" * 126 + extra


TOO_LONG = [
	msvc_templates(11),
	msvc_templates(14),
	msvc_templates(60),
	msvc_templates(40, copies=9),
	msvc_parameters(1),
	msvc_parameters(6),
	msvc_local_scope(18),
	itanium_member_pointers(60),
	rust_tuples(60),
]


def test_generators():
	assert p.demangle(msvc_templates(2)) == "void __cdecl f(class B<class A<int>, class A<int>, class A<int>>)"
	assert p.demangle(msvc_parameters(0)).startswith("void __cdecl f(void (__cdecl *)(int, int), void (__cdecl *)(")
	assert p.demangle(msvc_local_scope(1)) == "int `void __cdecl f(class A<int>)'::`2'::x"
	assert p.demangle(itanium_member_pointers(1)) == "f(A, A A::*, A A::* A A::*::*)"
	assert p.demangle(rust_tuples(1)) == "a::f::<(u32, u32), ((u32, u32), (u32, u32))>"


def test_demangle_rejects_exponential_output():
	for name in TOO_LONG:
		start = time.perf_counter()
		assert p.demangle(name) == "", name
		assert time.perf_counter() - start < 2, name


def test_demangle_structured_rejects_exponential_output():
	for name in TOO_LONG:
		start = time.perf_counter()
		assert p.demangle_structured(name) is None, name
		assert time.perf_counter() - start < 2, name
	start = time.perf_counter()
	assert p.demangle_structured_many(TOO_LONG) == [None] * len(TOO_LONG)
	assert time.perf_counter() - start < 4


def test_text_length_limit():
	name = itanium_long_parameters()
	text = "f(" + ", ".join(["a" * 3935] * 127) + ")"
	assert len(text) == 500000
	assert p.demangle(name) == text
	sym = p.demangle_structured(name)
	assert sym is not None
	assert sym[p.SYM_TEXT] == text

	name = itanium_long_parameters("i")
	assert p.demangle(name) == ""
	assert p.demangle_structured(name) is None
	assert p.demangle_structured_many([name, "_Z1fi"])[0] is None

	# 100,000 parameters make a text of 500,001 bytes
	assert len(p.demangle("_Z1f" + "i" * 99999)) == 499996
	assert p.demangle("_Z1f" + "i" * 100000) == ""
	# a Rust legacy name
	assert p.demangle("_ZN" + "9aaaaaaaaa" * 60000 + "17h0123456789abcdefE") == ""


def test_long_output_within_the_budget():
	name = msvc_templates(10)
	text = p.demangle(name)
	assert len(text) == 364145
	sym = p.demangle_structured(name)
	assert sym is not None
	assert sym[p.SYM_TEXT] == text

	assert len(p.demangle(msvc_parameters(0))) == 46892
	assert len(p.demangle(itanium_member_pointers(12))) == 81888
	assert len(p.demangle(rust_tuples(12))) == 114654


def test_budget_is_per_name():
	names = ["?f@@YAXH@Z", msvc_templates(60), "_Z1fi", itanium_member_pointers(60), "?g@@YAXH@Z", rust_tuples(60)]
	texts = ["void __cdecl f(int)", "", "f(int)", "", "void __cdecl g(int)", ""]
	for _ in range(3):
		assert [p.demangle(name) for name in names] == texts
		syms = p.demangle_structured_many(names)
		assert [None if sym is None else sym[p.SYM_TEXT] for sym in syms] == [text or None for text in texts]
		assert [p.demangle_structured(name) for name in names] == syms


def test_budget_is_per_thread():
	failures = []

	def work(name, text):
		for _ in range(20):
			if p.demangle(name) != text:
				failures.append(name)
			syms = p.demangle_structured_many([name, "_Z1fi"])
			if (syms[0] is None) != (text == "") or syms[1] is None:
				failures.append(name)

	threads = [
		threading.Thread(target=work, args=(msvc_templates(60), "")),
		threading.Thread(target=work, args=("?f@@YAXH@Z", "void __cdecl f(int)")),
		threading.Thread(target=work, args=(itanium_member_pointers(60), "")),
		threading.Thread(target=work, args=("_Z1gi", "g(int)")),
	]
	for t in threads:
		t.start()
	for t in threads:
		t.join()
	assert not failures
