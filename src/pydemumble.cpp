#include <nanobind/nanobind.h>
#include <nanobind/stl/string.h>
#include <llvm/Demangle/Demangle.h>
#include <swift/Demangling/Demangle.h>
#include "rust_legacy_demangle.h"
#include <cstdlib>
#include <string>

#define __PYDEMUMBLE_VERSION__ "0.1.3"

namespace pydemumble
{
	// The longest Microsoft name that `demangle()` parses.
	// MSVC replaces a name that is longer than 4096 bytes with a hash, and the Microsoft demangler of LLVM
	// overflows the stack on some crafted long names.
	static const size_t MAX_MICROSOFT_NAME_LENGTH = 16384;

	// Copies a string that a demangler allocated with malloc and frees the string.
	static std::string take(char* result)
	{
		std::string out(result);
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
		if (func_name.length() > 1 && (result = llvm::itaniumDemangle(func_name)) != NULL) {
			return take(result);
		}
		if ((result = llvm::rustDemangle(func_name)) != NULL) {
			return take(result);
		}
		if (func_name.length() <= MAX_MICROSOFT_NAME_LENGTH
				&& (result = llvm::microsoftDemangle(func_name, &nUsed, NULL)) != NULL) {
			return take(result);
		}
		if (swift::Demangle::isSwiftSymbol(func_name)) {
			swift::Demangle::DemangleOptions opt;
			opt.SynthesizeSugarOnTypes = true;
			std::string swiftResult = swift::Demangle::demangleSymbolAsString(func_name, opt);
			if (swiftResult != func_name) {
				return swiftResult;
			}
		}
		return "";
	}

	std::string version()
	{
		return std::string(__PYDEMUMBLE_VERSION__);
	}

	NB_MODULE(pydemumble, m) {
		m.def("demangle", &demangle);
		m.attr("__version__") = version();
	}
}

