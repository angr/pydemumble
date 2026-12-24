#include <nanobind/nanobind.h>
#include <nanobind/stl/string.h>
#include <llvm/Demangle/Demangle.h>
#include <swift/Demangling/Demangle.h>
#include "rust_legacy_demangle.h"
#include "structured/structured.h"
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#define __PYDEMUMBLE_VERSION__ "0.1.3"

namespace pydemumble
{
	// The longest Microsoft name that `demangle()` parses.
	// MSVC replaces a name that is longer than 4096 bytes with a hash, and the Microsoft demangler of LLVM
	// overflows the stack on some crafted long names.
	static const size_t MAX_MICROSOFT_NAME_LENGTH = 16384;

	// Copies a string that a demangler allocated with malloc and frees the string.
	// Returns an empty string if the demangled text is longer than `MaxTextLength`.
	static std::string take(char* result)
	{
		std::string out;
		if (strlen(result) <= structured::MaxTextLength) {
			out = result;
		}
		free(result);
		return out;
	}

	std::string demangle(std::string& func_name)
	{
		size_t nUsed = func_name.length();
		char* result = NULL;
		if ((result = rustLegacyDemangle(func_name)) != NULL) {
			return take(result);
		}
		{
			structured::OutputBudgetScope budget;
			if (func_name.length() > 1) {
				result = llvm::itaniumDemangle(func_name);
			}
			if (result == NULL && !budget.exhausted()) {
				result = llvm::rustDemangle(func_name);
			}
			if (result == NULL && !budget.exhausted() && func_name.length() <= MAX_MICROSOFT_NAME_LENGTH) {
				result = llvm::microsoftDemangle(func_name, &nUsed, NULL);
			}
			if (budget.exhausted()) {
				// The demangled name is too long, and a demangler may have returned a part of it.
				free(result);
				return "";
			}
			if (result != NULL) {
				return take(result);
			}
		}
		if (swift::Demangle::isSwiftSymbol(func_name)) {
			swift::Demangle::DemangleOptions opt;
			opt.SynthesizeSugarOnTypes = true;
			std::string swiftResult = swift::Demangle::demangleSymbolAsString(func_name, opt);
			if (swiftResult != func_name && swiftResult.length() <= structured::MaxTextLength) {
				return swiftResult;
			}
		}
		return "";
	}

	std::string version()
	{
		return std::string(__PYDEMUMBLE_VERSION__);
	}

	namespace nb = nanobind;
	using structured::Builder;

	// Converts the tree that starts at token `at` into a Python object and moves `at` past the tree.
	// Returns a new reference, or NULL with a Python error set.
	static PyObject* to_python(const Builder& b, size_t& at, std::vector<PyObject*>& slots)
	{
		const Builder::Token& t = b.Tokens[at++];
		switch (t.Kind) {
		case Builder::TK_None:
			return Py_NewRef(Py_None);
		case Builder::TK_False:
			return Py_NewRef(Py_False);
		case Builder::TK_True:
			return Py_NewRef(Py_True);
		case Builder::TK_Int:
			return PyLong_FromLongLong(t.V);
		case Builder::TK_BigInt: {
			std::string digits(b.view(t));
			return PyLong_FromString(digits.c_str(), NULL, 10);
		}
		case Builder::TK_Str:
			return PyUnicode_DecodeUTF8(b.Chars.data() + t.V, (Py_ssize_t)t.N, "replace");
		case Builder::TK_Tuple: {
			PyObject* tuple = PyTuple_New((Py_ssize_t)t.N);
			if (tuple == NULL) {
				return NULL;
			}
			for (uint32_t i = 0; i < t.N; ++i) {
				PyObject* item = to_python(b, at, slots);
				if (item == NULL) {
					Py_DECREF(tuple);
					return NULL;
				}
				PyTuple_SetItem(tuple, (Py_ssize_t)i, item);
			}
			if (t.V != 0) {
				slots[(size_t)t.V - 1] = tuple;
			}
			return tuple;
		}
		case Builder::TK_Ref:
			return Py_NewRef(slots[(size_t)t.V - 1]);
		}
		PyErr_SetString(PyExc_SystemError, "invalid structured demangling token");
		return NULL;
	}

	static bool utf8(PyObject* name, std::string_view& out)
	{
		if (!PyUnicode_Check(name)) {
			PyErr_SetString(PyExc_TypeError, "a mangled name must be a str");
			return false;
		}
		Py_ssize_t size = 0;
		const char* data = PyUnicode_AsUTF8AndSize(name, &size);
		if (data == NULL) {
			return false;
		}
		out = std::string_view(data, (size_t)size);
		return true;
	}

	struct gc_pause {
		int was_enabled;
		gc_pause() : was_enabled(PyGC_Disable()) {}
		~gc_pause() {
			if (was_enabled) {
				PyGC_Enable();
			}
		}
	};

	nb::object demangle_structured(nb::handle name)
	{
		std::string_view mangled;
		if (!utf8(name.ptr(), mangled)) {
			throw nb::python_error();
		}
		static thread_local Builder b;
		static thread_local std::vector<PyObject*> slots;
		b.clear();
		if (!structured::demangle(mangled, b)) {
			return nb::none();
		}
		slots.assign(b.NumSlots, NULL);
		size_t at = 0;
		PyObject* result = to_python(b, at, slots);
		if (result == NULL) {
			throw nb::python_error();
		}
		return nb::steal(result);
	}

	nb::object demangle_structured_many(nb::handle names)
	{
		// The number of names that we demangle between two acquisitions of the GIL.
		const Py_ssize_t chunk_size = 512;

		Py_ssize_t count = PySequence_Size(names.ptr());
		if (count < 0) {
			throw nb::python_error();
		}
		nb::object result = nb::steal(PyList_New(count));
		if (!result.is_valid()) {
			throw nb::python_error();
		}

		Builder b;
		std::vector<nb::object> items;
		std::vector<std::string_view> mangled;
		// The first token of each result, or -1 for None.
		std::vector<ptrdiff_t> starts;
		std::vector<PyObject*> slots;
		for (Py_ssize_t begin = 0; begin < count; begin += chunk_size) {
			Py_ssize_t end = begin + chunk_size < count ? begin + chunk_size : count;
			items.clear();
			mangled.clear();
			for (Py_ssize_t i = begin; i < end; ++i) {
				// The item keeps its UTF-8 buffer alive while we do not hold the GIL.
				nb::object item = nb::steal(PySequence_GetItem(names.ptr(), i));
				std::string_view view;
				if (!item.is_valid() || !utf8(item.ptr(), view)) {
					throw nb::python_error();
				}
				items.push_back(std::move(item));
				mangled.push_back(view);
			}

			b.clear();
			starts.clear();
			{
				nb::gil_scoped_release release;
				for (std::string_view view : mangled) {
					size_t start = b.next();
					starts.push_back(structured::demangle(view, b) ? (ptrdiff_t)start : -1);
				}
			}

			slots.assign(b.NumSlots, NULL);
			gc_pause pause;
			for (Py_ssize_t i = begin; i < end; ++i) {
				PyObject* item;
				if (starts[(size_t)(i - begin)] < 0) {
					item = Py_NewRef(Py_None);
				} else {
					size_t at = (size_t)starts[(size_t)(i - begin)];
					item = to_python(b, at, slots);
					if (item == NULL) {
						throw nb::python_error();
					}
				}
				PyList_SetItem(result.ptr(), i, item);
			}
		}
		return result;
	}

	// Returns a dict of enum name -> (is_flag, tuple of (member name, value)).
	static nb::object structured_enums()
	{
		nb::dict enums;
		for (const structured::EnumInfo* e = structured::Enums; e->Name != NULL; ++e) {
			nb::list members;
			for (const structured::TagInfo* t = e->Tags; t->Name != NULL; ++t) {
				members.append(nb::make_tuple(t->Name, t->Value));
			}
			enums[e->Name] = nb::make_tuple(e->IsFlag, nb::tuple(members));
		}
		return enums;
	}

	NB_MODULE(pydemumble, m) {
		m.def("demangle", &demangle);
		m.def("demangle_structured", &demangle_structured, nb::arg("name"),
			nb::sig("def demangle_structured(name: str) -> tuple | None"));
		m.def("demangle_structured_many", &demangle_structured_many, nb::arg("names"),
			nb::sig("def demangle_structured_many(names: collections.abc.Sequence[str]) -> list[tuple | None]"));
		m.attr("STRUCTURED_SCHEMA_VERSION") = structured::SchemaVersion;
		m.attr("_STRUCTURED_ENUMS") = structured_enums();
		m.attr("__version__") = version();
	}
}

