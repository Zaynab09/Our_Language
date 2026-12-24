# ZYRON — Metaclasses and diagnostics (feature prototype)

Owner: Ziyodullo (`feature/metaclasses`). Scope: sections 4, 5, 11, 12 and 16 of [LANGUAGE_SPEC.md](../../docs/LANGUAGE_SPEC.md).

This is a native C17 module, not a second implementation of the ZYRON
object model. The external interfaces below are **selected v0.1 contracts pending Team Lead review**; detailed numeric conversion and metaclass resolution remain open. The code demonstrates the contracts and
can be tested independently with a mock class backend. It does not yet execute
ZYRON programs.

## Build and tests

Requires a C17 compiler and CMake 3.21 or newer. From the repository root:

```sh
cmake -S modules/metaclasses -B modules/metaclasses/build
cmake --build modules/metaclasses/build --config Debug
ctest --test-dir modules/metaclasses/build -C Debug --output-on-failure
```

CTest registers six independently runnable suites: diagnostic,
diagnostic_boundaries, types, type_boundaries, factory, and factory_boundaries.
Run only a specific group with:

```sh
ctest --test-dir modules/metaclasses/build -C Debug -R metaclasses.factory --output-on-failure
```

Static contract checks (Python standard library; no C compiler required):

```sh
python -B -m unittest discover -s modules/metaclasses/tests -p "test_contracts.py" -v
```

These four checks compare the specification, API enum/name mappings and
CTest registration. They do not execute C code or replace CTest.

Alternatively, with GCC or Clang available as `cc`:

```sh
mkdir -p modules/metaclasses/build
cc -std=c17 -Wall -Wextra -Wpedantic -I modules/metaclasses/include modules/metaclasses/src/diagnostic.c modules/metaclasses/src/type_protocol.c modules/metaclasses/src/class_factory.c modules/metaclasses/tests/test_metaclasses.c -o modules/metaclasses/build/zyron_metaclasses_tests
./modules/metaclasses/build/zyron_metaclasses_tests
```

The standalone CMake project can later be added to the team build by Nozim;
no root build file, compiler instructions, runtime type layout or VM has been
created or changed by this feature.

## Selected API contracts (pending review)

### 1. Diagnostics and errors (`zyron/diagnostic.h`)

- `ZySourceSpan`: source-manager ID, byte range `[start_byte, end_byte)`,
  and one-based start/end line and column. Source ID zero denotes unknown.
  Columns count Unicode code points (not bytes or terminal display cells).
- `ZyError`: code, originating stage, source span and an owned, fixed-capacity
  UTF-8 message. Long messages are explicitly marked truncated. No allocation
  is required, so an allocation failure can be reported using this carrier.
- `zy_error_set`, `zy_error_clear`, `zy_error_present`: create, reset and
  inspect an error. Internal codes map to the 16 selected public fault names via `zy_error_fault_name`; internal-only codes return NULL. Success is distinct from failure, and iterator DONE is not an error.
- `zy_diagnostic_format`: writes a plain diagnostic to a caller-owned buffer and
  returns its required length (excluding NUL); no source manager or IO is embedded.
- `zy_diagnostic_format_source` adds the supplied source line and a caret
  at the code-point column; it falls back to the plain diagnostic for
  missing coordinates or tabbed lines. Terminal cell alignment for wide
  or combining characters is not implemented.

Example output:

```text
main.zy:3:5: semantic error [class]: invalid class declaration
```

The source manager supplies the file name at formatting time. Runtime errors
can be caught/unwound by the VM later; `attempt`, `rescue`, `ensure`, `trigger`,
stack traces, and conversion to the shared `fault` value are not implemented here.

### 2. Type protocol (`zyron/type_protocol.h`)

- `ZyTypeKind` covers the 21 approved type names. It describes annotations and
  observations provided by the shared Value module, not runtime value tags.
- `ZyTypeRef` may carry an opaque class identity for a specific instance type.
  These pointers are borrowed from the shared object/memory model.
- `zy_type_from_name` and `zy_type_name` map approved names and identifiers.
- `zy_type_match(expected, actual, callback, context)` returns YES, NO or
  DEFERRED instead of silently accepting unresolved checks. `dynamic` accepts
  valid known types; an actual `dynamic` against a concrete type is deferred.
  Equal concrete kinds match. Distinct concrete nonnumeric primitive kinds
  do not match. Numeric conversions and advanced structural/instance checks
  are deferred where applicable. Specific instance ancestry is delegated to
  the class backend. DEFERRED is **not** runtime permission to accept a value.

Only safe, agreed numeric implicit conversions are selected; exact precision
limits and conversion implementation remain open. Generics, nullable rules,
structural callability and class covariance also remain open. The runtime adapter must obtain actual types from
Yahyo's shared Value model; this module does not inspect raw values.

### 3. Class factory and metaclass hooks (`zyron/class_factory.h`)

`ZyClassDeclaration` borrows a name, base handles, the backend's namespace and
source span for a synchronous call. `ZyClassBackend` supplies `create` and
`discard` callbacks. A caller may select optional `ZyMetaclassHooks` explicitly.

The selected flow is:

1. Clear the output/error and validate the declaration's required fields.
2. Run `before_create` if supplied; a failure stops creation.
3. Call the shared backend, which actually creates and roots the class.
4. Run `after_create` if supplied; a failure discards the provisional class.
5. Return the successfully created class handle to the caller.

Any callback failure propagates its diagnostic; missing diagnostics are supplied
by the factory. Missing error positions fall back to the declaration span.
The backend must keep the result rooted during creation/hooks and must not
publish the provisional class before the factory succeeds. On failure the
factory calls `discard` once for any non-null provisional result. On success,
ownership/root transfer follows the backend's agreed GC contract. Hooks must
not retain borrowed declarations or publish/discard provisional objects.

The backend, not this module, owns class layouts, namespaces, identifier rules,
inheritance, MRO, descriptors and allocation. Selected syntax is `blueprint User(meta=Meta):` and constructor `init(this, ...)`. The factory rejects more than one base in v0.1; its list interface reserves future multiple inheritance. The parser and VM must resolve meta= and wire hooks; this prototype does not implement that grammar.

## Integration checklist

| Owner | Contract to review |
| --- | --- |
| Umed | Opaque class handle, namespace and factory backend, ancestry callback |
| Yahyo | Annotation IDs, mapping actual shared Value types, deferred checks |
| Ibrohim | Lifetime of handles and provisional GC roots/discard |
| Firuz / Zaynab | Source IDs, byte ranges, column units, and diagnostic categories |
| Behruz | Semantic errors, annotation checks and source spans |
| Yusuf | VM error propagation, fault objects, unwinding and runtime checks |
| Nozim | Integrate standalone library and CTest target into the shared build |

## Test coverage and remaining work

`tests/test_metaclasses.c` checks span preservation, message ownership and
truncation, diagnostic formatting, all 21 type names, all 16 public fault names, source-line carets, known mismatch, deferred
checks and delegated class ancestry; plain class creation, hook order, invalid
declarations (including multiple bases), hook rejection, backend failure and rollback after finalization
failure. The only concrete `ZyClass` definition is a test double.

These are native module tests. Actual `blueprint` and `attempt/rescue/ensure`
examples from the language specification must become integration tests when the
parser, class model, compiler and VM exist. Until the team confirms the API and
the tests have actually been run, the feature must not be marked verified.
