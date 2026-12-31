# pydemumble

pydemumble is a Python binding for [demumble](https://github.com/nico/demumble).

## Demangling

```python
>>> import pydemumble
>>> pydemumble.demangle("_Z4funcPci")
'func(char*, int)'
```

`demangle()` supports Itanium C++, Microsoft C++, Rust and Swift names.
It returns an empty string if the name is not a mangled name.

## Structured demangling

`demangle_structured()` demangles an Itanium or Microsoft C++ name into nested tuples.
Use it to get the qualified name, the parameter types and the symbol kind without parsing the demangled string.

```python
>>> from pydemumble import *
>>> sym = demangle_structured("?get@Klass@@QEBAHPEBD@Z")
>>> sym[SYM_TEXT]
'public: int __cdecl Klass::get(char const *) const'
>>> sym[SYM_NAME_TEXT]
'Klass::get'
>>> SymbolKind(sym[SYM_KIND]), MemberKind(sym[SYM_MEMBER]), Access(sym[SYM_ACCESS])
(<SymbolKind.FUNCTION: 1>, <MemberKind.INSTANCE: 3>, <Access.PUBLIC: 1>)
>>> sym[SYM_FUNCTION][FN_RETURN]
(1, 0, 'int')
>>> sym[SYM_FUNCTION][FN_PARAMS]
((5, 0, (1, 1, 'char')),)
```

`demangle_structured(name)` returns a Symbol, or `None` in the following cases:

- `demangle(name)` does not treat the name as a C++ name (for example, a Rust name, a Swift name, or a name that is
  not mangled).
- The name exceeds one of the limits (see Limits).

`demangle_structured_many(names)` demangles a sequence of names and returns a list with one entry for each name.
It releases the GIL while it demangles.

The tuples only contain tuples, ints, strs, bools and `None`.
Each tag is an int that is equal to a member of an `IntEnum` class of pydemumble.
`STRUCTURED_SCHEMA_VERSION` (currently 1) changes when a tuple layout or a tag value changes.
[`src/pydemumble/__init__.pyi`](src/pydemumble/__init__.pyi) specifies the type of every tuple and the value of
every tag.

*Symbol*.

| Index | Constant | Content |
|---|---|---|
| 0 | `SYM_TEXT` | The demangled string. It is equal to `demangle(name)`. |
| 1 | `SYM_SCHEME` | `Scheme`: `ITANIUM` or `MICROSOFT`. |
| 2 | `SYM_KIND` | `SymbolKind`. Kinds 1 to 8 (`FUNCTION` and the thunk kinds) are functions. |
| 3 | `SYM_NAME_TEXT` | The qualified name as it appears in the demangled string, or `None`. |
| 4 | `SYM_NAME` | The components of the qualified name, outermost first. |
| 5 | `SYM_FUNCTION` | The function Type of a function or a thunk, or `None`. |
| 6 | `SYM_TYPE` | The Type of a Microsoft variable, or the class of an Itanium vtable or typeinfo, or `None`. |
| 7 | `SYM_MEMBER` | `MemberKind`: `UNKNOWN`, `NON_MEMBER`, `STATIC`, `INSTANCE` or `VIRTUAL`. |
| 8 | `SYM_ACCESS` | `Access`: `NONE`, `PUBLIC`, `PROTECTED` or `PRIVATE`. Only Microsoft names specify it. |
| 9 | `SYM_NAME_KIND` | The `ComponentKind` of the last name component, such as `CONSTRUCTOR` or `OPERATOR`. |
| 10 | `SYM_THUNK` | The offsets of a thunk, or `None`. |
| 11 | `SYM_CLONE_SUFFIX` | The suffix of an Itanium clone, such as `".cold"`, or `None`. |

*Type*. Every Type starts with a `TypeKind` and a bit mask of `Qualifier` (`CONST`, `VOLATILE`, `RESTRICT`,
`UNALIGNED`).

| `TypeKind` | Layout |
|---|---|
| `BUILTIN` | `(1, qualifiers, name)` |
| `NAMED` | `(2, qualifiers, text, TagKind, components)` |
| `OTHER` | `(3, qualifiers, text)`; a type that is only available as text |
| `INTEGER` | `(4, 0, text, value)`; only as a template argument |
| `POINTER`, `LVALUE_REFERENCE`, `RVALUE_REFERENCE` | `(5 \| 6 \| 7, qualifiers, pointee)` |
| `MEMBER_POINTER` | `(8, qualifiers, pointee, class_type)` |
| `ARRAY` | `(9, qualifiers, element, length)`; `length` is `None` if it is unknown |
| `FUNCTION` | `(10, qualifiers, return_type, parameters, CallingConvention, variadic, this_qualifiers, RefQualifier, FunctionFlag bits)` |

The return type of a function is `None` if the mangled name does not have it, which is the case for constructors,
destructors and most Itanium functions that are not templates.
The parameters do not include `this`.

*Component*. `(ComponentKind, text, base, template_arguments, detail, abi_tags)`

- `text` is the component as it appears in the demangled string, and `base` is the name without template arguments
  and ABI tags (`None` if it is equal to `text`).
- `template_arguments` is a tuple of Types, or `None` if the component is not a template specialization.
- `detail` is the target Type of a `CONVERSION_OPERATOR`, the parameter Types of an Itanium `LAMBDA`, or the variant
  number of an Itanium constructor or destructor (the digit of `C1`, `C2`, `D0`, `D1`, ...).

*Thunk*. `(static_offset, vtordisp_offset, vbptr_offset, vboffset_offset, vtable_offset, this_adjustment,
vcall_offset, return_adjustment, return_vcall_offset)`. The first five offsets are for Microsoft thunks and the
last four offsets are for Itanium thunks. An offset that the thunk does not have is `None`.

*Limits*. `demangle_structured()` returns `None` for a name that exceeds one of the following limits:

- 4096 bytes for a Microsoft name and 16384 bytes for an Itanium name. A name must not contain a NUL character.
- About 125 nested template argument lists or 250 nested pointers for a Microsoft name, and about 130 nested
  template argument lists or 400 nested pointers for an Itanium name.
- 500,000 bytes of demangled text.
- 2 MiB of output buffers. LLVM prints the template names of a Microsoft name while it parses the name, and it
  prints the whole name at the end. The limit counts the memory that all these buffers allocate for one name.
  The longest name of a large Windows binary that we checked has 14,714 bytes of text and needs 146 KB of buffers.
- 4 MiB of text for the parts of a name. For an Itanium name, this size is estimated before printing, and the
  estimate can be several times the real size.

`demangle()` also has the limit on the demangled text and the limit on the output buffers. It returns `""` for a
name that exceeds one of them.

*Scripts*. `scripts/check_structured_corpus.py` compares `demangle_structured()` with `demangle()` on a file of
mangled names, and `scripts/fuzz_structured.py` does the same on mutated names.

## Changelog

### 0.2.0

- Add `demangle_structured()` and `demangle_structured_many()`.
- `demangle()` frees the strings that the LLVM demanglers return.
- `demangle()` does not parse Microsoft names that are longer than 16384 bytes. These names used to overflow the
  stack.
- The native module is no longer built with `-Os`. `demangle()` is about two times faster.
- `demangle()` returns `""` for a name whose demangled text is longer than 500,000 bytes.
- `demangle()` returns `""` for a Microsoft name, an Itanium name, or a Rust v0 name whose demangled text needs more
  than 2 MiB of output buffers. A name of about 250 bytes can demangle into gigabytes of text, and such a name
  used to abort the process when the memory ran out.
