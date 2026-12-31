#!/usr/bin/env python3
"""
Check demangle_structured() against demangle() on a corpus of mangled names.

usage: check_structured_corpus.py NAMES [NAMES ...]

Each NAMES file is either a JSON object whose keys are mangled names or a text file with one mangled name per line.
The script exits with status 1 if any rendered string differs from demangle().
"""

from __future__ import annotations

import collections
import json
import sys

import pydemumble
from pydemumble import SymbolKind, TypeKind


def load_names(path: str) -> list[str]:
	with open(path, encoding="utf-8", errors="surrogateescape") as f:
		if path.endswith(".json"):
			return list(json.load(f))
		return [line.rstrip("\n") for line in f]


def count_types(t: tuple, counts: collections.Counter) -> None:
	kind = t[pydemumble.TYPE_KIND]
	counts[TypeKind(kind).name] += 1
	if kind == TypeKind.FUNCTION:
		if t[pydemumble.FN_RETURN] is not None:
			count_types(t[pydemumble.FN_RETURN], counts)
		for param in t[pydemumble.FN_PARAMS]:
			count_types(param, counts)
	elif kind >= TypeKind.POINTER:
		count_types(t[pydemumble.TYPE_INNER], counts)
		if kind == TypeKind.MEMBER_POINTER:
			count_types(t[pydemumble.MEMBER_POINTER_CLASS], counts)


def check(path: str) -> bool:
	names = load_names(path)
	results = pydemumble.demangle_structured_many(names)
	kinds: collections.Counter = collections.Counter()
	param_types: collections.Counter = collections.Counter()
	mismatches = []
	text_params = []
	functions = 0
	unstructured = 0
	for name, result in zip(names, results):
		expected = pydemumble.demangle(name)
		if result is None:
			kinds["None"] += 1
			if expected:
				unstructured += 1
			continue
		kinds[SymbolKind(result[pydemumble.SYM_KIND]).name] += 1
		if result[pydemumble.SYM_TEXT] != expected or result != pydemumble.demangle_structured(name):
			mismatches.append(name)
		function = result[pydemumble.SYM_FUNCTION]
		if function is not None:
			functions += 1
			before = param_types[TypeKind.OTHER.name]
			for param in function[pydemumble.FN_PARAMS]:
				count_types(param, param_types)
			if param_types[TypeKind.OTHER.name] != before:
				text_params.append(name)

	print(f"{path}: {len(names)} names")
	print(f"  string mismatches with demangle(): {len(mismatches)}")
	print(f"  names that only demangle() handles: {unstructured}")
	print(f"  symbols with a function type: {functions}")
	print(f"  functions with a parameter that is only text: {len(text_params)}")
	print("  symbol kinds: " + ", ".join(f"{kind} {n}" for kind, n in kinds.most_common()))
	print("  type kinds in parameters: " + ", ".join(f"{kind} {n}" for kind, n in param_types.most_common()))
	for name in mismatches[:5]:
		print(f"  MISMATCH {name}")
	for name in text_params[:5]:
		print(f"  TEXT PARAMETER {name}")
	return not mismatches


def main() -> int:
	if len(sys.argv) < 2:
		print(__doc__.strip())
		return 2
	ok = True
	for path in sys.argv[1:]:
		ok = check(path) and ok
	return 0 if ok else 1


if __name__ == "__main__":
	sys.exit(main())
