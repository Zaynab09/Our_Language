# ZYRON — Metaclasses and diagnostics (feature prototype)

Owner: Ziyodullo (`feature/metaclasses`). Scope: sections 4, 5, 11, 12 and 16 of [LANGUAGE_SPEC.md](../../docs/LANGUAGE_SPEC.md). Module decisions are documented in [METACLASSES_SPEC.md](../../docs/METACLASSES_SPEC.md).

This is a native C17 module, not a second implementation of the ZYRON
object model. The external interfaces below are **selected v0.1 contracts pending Team Lead review**; metaclass resolution remains open; numeric annotation conversion follows the approved Value API. The code demonstrates the contracts and
can be tested independently with a mock class backend. It does not yet execute
ZYRON programs.

## Build and tests

Requires a C17 compiler and CMake 3.21 or newer. From the repository root:

```sh
cmake -S modules/metaclasses -B modules/metaclasses/build
cmake --build modules/metaclasses/build --config Debug
ctest --test-dir modules/metaclasses/build -C Debug --output-on-failure
```

CTest registers nineteen independently runnable suites: diagnostic,
diagnostic_boundaries, types, type_boundaries, factory, factory_boundaries,
value_status, fault_create, fault_trigger, fault_value, type_bridge,
implicit_conversion, literal_conversion, umed_plain, umed_hooks,
umed_rollback, umed_foreign, umed_metaclass_compatibility, and umed_status.
Run only a specific group with:

```sh
ctest --test-dir modules/metaclasses/build -C Debug -R metaclasses.factory --output-on-failure
```

Static contract checks (Python standard library; no C compiler required):

```sh
python -B -m unittest discover -s modules/metaclasses/tests -p "test_contracts.py" -v
```

These eight checks compare the specification, API enum/name mappings and
CTest registration. They do not execute C code or replace CTest.

### Native tests without Docker or CMake

With Python 3 and a C17 GCC/Clang compiler (including Windhawk's bundled
Clang on Windows), run all 19 standalone suites from the repository root:

```sh
python -B modules/metaclasses/tests/run_native.py --werror
python -B modules/metaclasses/tests/run_native.py --release --werror
```

The script compiles the four test executables in a temporary directory,
reads the default suite registrations from CMakeLists.txt, runs each suite
individually, and returns a nonzero exit code on failure. Use `--cc` to
choose a compiler and `--target` for an optional Clang target triple.

Verified 2026-12-25: Windows x64, Clang 20.1.3 (Windhawk), C17,
19/19 suites passed in both Debug (-O0) and Release (-O2), with -Werror.
This is a direct native run, not an invocation of CTest. The 19 standalone
suites do not cover the real runtime. A separate native run has verified
13/13 integration scenarios in both Debug and Release against actual Umed
classes, Value, GC and Behruz call frames. See [INTEGRATION_TESTS.md](INTEGRATION_TESTS.md)
for commands, tested revisions and remaining VM tasks.

The optional async rescue bridge `zyron/async_rescue.h` uses Shohrux's
typed scheduler and Behruz's call frames. See [ASYNC_RESCUE_API.md](ASYNC_RESCUE_API.md)
for the additional real async tests and the VM handoff, including cancellation.

The standalone CMake project can later be added to the team build by Nozim;
no root build file, compiler instructions, runtime type layout or VM has been
created or changed by this feature.

## Selected API contracts (pending review)

### 1. Diagnostics and errors (`zyron/diagnostic.h`)

- `ZyDiagnosticSpan`: source-manager ID, byte range `[start_byte, end_byte)`,
  and one-based start/end line and column. Source ID zero denotes unknown.
  Columns count Unicode code points (not bytes or terminal display cells).
  Renamed from the prototype ZySourceSpan to avoid a conflicting definition
  with the shared Lexer/AST ZySourceSpan in include/zyron/source_span.h.
  VM/Compiler must resolve shared byte spans to diagnostic coordinates.
- `ZyError`: code, originating stage, source span and an owned, fixed-capacity
  UTF-8 message. Long messages are explicitly marked truncated. No allocation
  is required, so an allocation failure can be reported using this carrier.
- `zy_error_set`, `zy_error_clear`, `zy_error_present`: create, reset and
  inspect an error. Internal codes map to the 18 public fault names via `zy_error_fault_name`; internal-only codes return NULL. Success is distinct from failure, and iterator DONE is not an error.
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
and stack traces belong to the compiler/VM. Conversion to a shared fault
value is implemented; see [FAULT_API.md](FAULT_API.md).

### Value status adapter

The authoritative contract is Yahyo's [VALUE_API.md, section 4](https://github.com/Zaynab09/Our_Language/blob/a025641b323f95cdca3fba5da73979317a3ddc6c/docs/VALUE_API.md#ошибки), approved on 2026-12-25.
The shared enum is in `include/zyron/value.h` (commit 7130bef3165f4b4519ae9db78cd4d45a8a410aed).
`zy_error_from_value_status(status, span, error)` returns the internal
ZyErrorCode and fills an optional caller-owned error without allocation.
OK clears any stale error; other statuses preserve the supplied span and
report a runtime diagnostic.

| Value status | Public fault |
| --- | --- |
| ZY_VAL_OK | None (success) |
| ZY_VAL_OVERFLOW | OverflowError |
| ZY_VAL_ZERO_DIVIDE | ZeroDivisionError |
| ZY_VAL_BAD_SHIFT | ValueError |
| ZY_VAL_BAD_VALUE | ValueError |
| ZY_VAL_BAD_TEXT | ValueError |
| ZY_VAL_BAD_TYPE | TypeError |
| ZY_VAL_UNHASHABLE | TypeError |
| ZY_VAL_TOO_DEEP | RecursionError |
| ZY_VAL_OOM | MemoryError |
| ZY_VAL_UNSUPPORTED | Internal integration error, no public fault |
| Unknown status | Internal error, no public fault |

Production builds use the actual shared header via ZYRON_VALUE_INCLUDE_DIR
(default: repository include directory). If it is missing, standalone CTest
builds the adapter using the minimal test-only Value API fixture from the verified
upstream header; the production library does not use that fixture.
The fault adapter allocates a shared GC leaf for each public error. The VM
is responsible for rooting it while unwinding and handling internal failures
separately. See [FAULT_API.md](FAULT_API.md) for the handoff and remaining
integration checks.

### 2. Type protocol (`zyron/type_protocol.h`)

- `ZyTypeKind` covers the 21 local annotation identifiers, not shared Value tags.
  Constants are namespaced as `ZY_META_TYPE_*`; functions as `zy_meta_type_*`.
  This avoids C identifier/linker collisions with Yahyo's `zyron/type.h`.
- `ZyTypeRef` may carry an opaque class identity for a specific instance type.
  These pointers are borrowed from the shared object/memory model.
- `zy_meta_type_from_name` and `zy_meta_type_name` map local identifiers.
- `zy_meta_type_match(expected, actual, callback, context)` returns YES, NO or
  DEFERRED. Unknown actual dynamic requires a runtime check; whole -> real
  requires conversion (DEFERRED); other mismatched built-in kinds are NO.
  Specific instance ancestry remains delegated to the class backend.
- `zyron/type_adapter.h` bridges local IDs to shared `ZyType` by name and delegates
  actual conversions to `zy_type_coerce` or `zy_type_coerce_literal`. No duplicate
  production numeric conversion. See [TYPE_API.md](TYPE_API.md) for rules,
  integration and error handling.

Generics, nullable annotations, structural protocols and class covariance
remain future work. Specific class checks must not be bypassed by the adapter,
which handles only built-in annotation kinds.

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

The production bridge in `zyron/umed_adapter.h` delegates actual class
creation, member definition and MRO to Umed's classes API. It retains the
input object values and provisional class across native callbacks, releases
on rollback, automatically inherits and binds the GC-traced metaclass via
Umed's getter/setter, and transfers one external reference on success. See
[UMED_INTEGRATION.md](UMED_INTEGRATION.md) for the native and optional real
GC/class tests and the remaining VM resolver contract.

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
truncation, diagnostic formatting, all 21 type names, all 18 public fault names, source-line carets, known mismatch, deferred
checks and delegated class ancestry; plain class creation, hook order, invalid
declarations (including multiple bases), hook rejection, backend failure and rollback after finalization
failure. Any local concrete `ZyClass` definition is test-only; production uses Umed's real type. Fault tests use a
separate mock heap (not a real GC) and exercise creation, trigger and status
conversion, including deterministic allocation failure.

These are native module tests. Actual `blueprint` and `attempt/rescue/ensure`
examples from the language specification must become integration tests when the
parser, class model, compiler and VM are connected. The standalone tests
and real class/Value/GC/frame C API tests are verified; the full language
integration is not yet verified.
