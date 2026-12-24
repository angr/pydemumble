#!/usr/bin/env python3
"""
Run demangle_structured() on mutated mangled names.

usage: fuzz_structured.py NAMES COUNT [SEED]

NAMES is either a JSON object whose keys are mangled names or a text file with one mangled name per line.
The script mutates COUNT names and checks each result against demangle(). Run it with a sanitizer build of
pydemumble to find memory errors.
"""

from __future__ import annotations

import collections
import json
import random
import sys

import pydemumble

ALPHABET = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz_?@$.<>*&: \x00\x7f\u00e9\u4e2d"


def load_names(path: str) -> list[str]:
	with open(path, encoding="utf-8") as f:
		if path.endswith(".json"):
			return list(json.load(f))
		return [line.rstrip("\n") for line in f]


def mutate(rng: random.Random, name: str, other: str) -> str:
	for _ in range(rng.choice((1, 1, 1, 2, 3, 8))):
		if not name:
			return other
		i = rng.randrange(len(name))
		j = min(len(name), i + rng.choice((1, 1, 2, 4, 16)))
		op = rng.randrange(8)
		if op == 0:
			name = name[:i] + rng.choice(ALPHABET) + name[i + 1 :]
		elif op == 1:
			name = name[:i] + name[j:]
		elif op == 2:
			name = name[:i] + rng.choice(ALPHABET) + name[i:]
		elif op == 3:
			name = name[:j] + name[i:j] * rng.choice((1, 2, 50)) + name[j:]
		elif op == 4:
			name = name[:i]
		elif op == 5:
			k = rng.randrange(len(other) + 1)
			name = name[:i] + other[k:]
		elif op == 6:
			k = rng.randrange(len(other) + 1)
			name = name[:i] + other[k : k + 8] + name[i:]
		else:
			name = name[:i] + rng.choice("0123456789") + name[i + 1 :]
	return name


def check_value(value: object) -> None:
	if type(value) is tuple:
		for item in value:
			check_value(item)
	elif value is not None and type(value) not in (int, str, bool):
		raise AssertionError(f"unexpected {type(value)}")


def main() -> int:
	if len(sys.argv) < 3:
		print(__doc__.strip())
		return 2
	names = load_names(sys.argv[1])
	count = int(sys.argv[2])
	rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 0)
	outcomes: collections.Counter = collections.Counter()
	mismatches = 0
	for begin in range(0, count, 4096):
		batch = [mutate(rng, rng.choice(names), rng.choice(names)) for _ in range(min(4096, count - begin))]
		results = pydemumble.demangle_structured_many(batch)
		for name, result in zip(batch, results):
			expected = pydemumble.demangle(name)
			if result is None:
				if expected and (name.startswith("?") or name.startswith("_Z")) and "\x00" not in name:
					outcomes["None, demangle() has a result"] += 1
					if outcomes["None, demangle() has a result"] <= 10:
						print(f"ONLY demangle() {name!r}")
				else:
					outcomes["None"] += 1
				continue
			outcomes["structured"] += 1
			check_value(result)
			if result[pydemumble.SYM_TEXT] != expected or result != pydemumble.demangle_structured(name):
				mismatches += 1
				print(f"MISMATCH {name!r}")
	print(f"{sys.argv[1]}: {count} mutated names, {mismatches} mismatches")
	print("  " + ", ".join(f"{outcome} {n}" for outcome, n in outcomes.most_common()))
	return 1 if mismatches else 0


if __name__ == "__main__":
	sys.exit(main())
