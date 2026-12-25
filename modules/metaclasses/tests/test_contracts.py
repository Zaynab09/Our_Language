"""Static contract checks; no C compiler required.

These checks detect documentation/API drift, not runtime behavior.
Run from the root: python -m unittest discover -s modules/metaclasses/tests -p "test_contracts.py" -v
"""
from pathlib import Path
import re
import unittest

MODULE = Path(__file__).resolve().parents[1]
ROOT = MODULE.parents[1]


def read(path):
    return path.read_text(encoding="utf-8")


def section(text, start, end):
    return text.split(start, 1)[1].split(end, 1)[0]


class ContractTests(unittest.TestCase):
    def test_fault_names_match_spec(self):
        spec = section(read(ROOT / "docs/METACLASSES_SPEC.md"),
                       "## Категории ошибок и диагностика", "## Асинхронные ошибки и отмена")
        documented = re.findall(r"^\| (\w+(?:Error|Iteration)) \|", spec, re.M)
        source = section(read(MODULE / "src/diagnostic.c"),
                         "const char *zy_error_fault_name(", "const char *zy_error_phase_name(")
        mapping = re.findall(r'case (ZY_ERROR_\w+): return "(\w+)";', source)
        self.assertEqual(len(documented), 18)
        self.assertEqual(len(mapping), 18)
        self.assertEqual(len(set(documented)), 18)
        self.assertEqual(len({code for code, _ in mapping}), 18)
        self.assertEqual(set(documented), {name for _, name in mapping})
        self.assertIn(("ZY_ERROR_KEY", "KeyError"), mapping)
        self.assertIn(("ZY_ERROR_CANCELLED", "CancelledError"), mapping)

    def test_internal_error_codes_declared_and_named(self):
        header = section(read(MODULE / "include/zyron/diagnostic.h"),
                         "typedef enum ZyErrorCode", "} ZyErrorCode;")
        declared = set(re.findall(r"\bZY_ERROR_\w+", header))
        source = section(read(MODULE / "src/diagnostic.c"),
                         "const char *zy_error_code_name(", "const char *zy_error_fault_name(")
        named = re.findall(r'case (ZY_ERROR_\w+): return "(\w+)";', source)
        self.assertEqual(declared, {code for code, _ in named})
        self.assertEqual(len(named), len(declared))
        self.assertEqual(len({name for _, name in named}), len(named))

    def test_type_names_match_spec_and_header(self):
        spec = section(read(ROOT / "docs/LANGUAGE_SPEC.md"), "## 5. Типы данных", "## 6. ")
        documented = re.findall(r"^\| `([a-z]+)` \|", spec, re.M)
        header = section(read(MODULE / "include/zyron/type_protocol.h"),
                         "typedef enum ZyTypeKind", "} ZyTypeKind;")
        declared = re.findall(r"\bZY_META_TYPE_([A-Z]+)", header)
        source = section(read(MODULE / "src/type_protocol.c"), "names[] = {", "};")
        implemented = re.findall(r'"([a-z]+)"', source)
        self.assertEqual(len(documented), 21)
        self.assertEqual(len(set(documented)), 21)
        self.assertEqual(documented, implemented)
        self.assertEqual(declared, ["INVALID"] + [name.upper() for name in implemented])

    def test_value_status_mapping(self):
        # Independent expectation from Value API section 4 (approved 2026-12-25).
        expected = {
            "ZY_VAL_OK": "ZY_ERROR_NONE",
            "ZY_VAL_OVERFLOW": "ZY_ERROR_OVERFLOW",
            "ZY_VAL_ZERO_DIVIDE": "ZY_ERROR_ZERO_DIVISION",
            "ZY_VAL_BAD_SHIFT": "ZY_ERROR_VALUE",
            "ZY_VAL_BAD_VALUE": "ZY_ERROR_VALUE",
            "ZY_VAL_BAD_TEXT": "ZY_ERROR_VALUE",
            "ZY_VAL_BAD_TYPE": "ZY_ERROR_TYPE",
            "ZY_VAL_UNHASHABLE": "ZY_ERROR_TYPE",
            "ZY_VAL_TOO_DEEP": "ZY_ERROR_RECURSION",
            "ZY_VAL_OOM": "ZY_ERROR_MEMORY",
            "ZY_VAL_UNSUPPORTED": "ZY_ERROR_INTERNAL",
        }
        fixture = read(MODULE / "tests/fixtures/zyron/value.h")
        declared = re.findall(r"\bZY_VAL_[A-Z_]+", fixture)
        self.assertEqual(set(declared), set(expected))
        self.assertEqual(len(declared), len(expected))
        real_header = ROOT / "include/zyron/value.h"
        if real_header.exists():
            enum = re.search(r"typedef enum\s*\{([^{}]*)\}\s*ZyValueStatus\s*;",
                             read(real_header), re.S)
            self.assertIsNotNone(enum)
            self.assertEqual(re.findall(r"\bZY_VAL_[A-Z_]+", enum.group(1)), declared)
        source = read(MODULE / "src/value_diagnostic.c")
        cases = re.findall(
            r"case (ZY_VAL_[A-Z_]+):\s*(?:zy_error_clear\(error\);\s*return|code =)"
            r"\s*(ZY_ERROR_[A-Z_]+);", source)
        self.assertEqual(len(cases), len(expected))
        self.assertEqual(dict(cases), expected)
        self.assertRegex(source, r"default:\s*code = ZY_ERROR_INTERNAL;")

    def test_ctest_suite_matches_test_runner(self):
        cmake = read(MODULE / "CMakeLists.txt")
        registration = re.search(r"foreach\(case ([^)]+)\)", cmake)
        self.assertIsNotNone(registration)
        declared = registration.group(1).split()
        runner = section(read(MODULE / "tests/test_metaclasses.c"),
                         "int main(int argc, char **argv)", "unsigned count")
        cases = re.findall(r'\{"([a-z_]+)", (test_\w+)\}', runner)
        self.assertEqual(declared, [name for name, _ in cases])
        self.assertEqual(len(set(declared)), 7)
        for _, function in cases:
            self.assertRegex(read(MODULE / "tests/test_metaclasses.c"),
                             r"static bool " + function + r"\(void\)")

    def test_fault_test_registration(self):
        cmake = read(MODULE / "CMakeLists.txt")
        registration = re.search(r"foreach\(fault_case ([^)]+)\)", cmake)
        self.assertIsNotNone(registration)
        runner = read(MODULE / "tests/test_fault.c")
        cases = re.findall(r'\{"(fault_[a-z_]+)", (test_\w+)\}', runner)
        self.assertEqual(registration.group(1).split(), [name for name, _ in cases])
        self.assertEqual(len(cases), 3)
        self.assertIn("PRIVATE src/value_diagnostic.c src/fault.c", cmake)
        self.assertIn("ZY_OBJ_FAULT", read(MODULE / "src/fault.c"))
        self.assertIn('target_include_directories(zyron_fault_tests PRIVATE include tests/fixtures)', cmake)

    def test_shared_type_adapter(self):
        cmake = read(MODULE / "CMakeLists.txt")
        cases = re.findall(r'\{"([a-z_]+)", (test_\w+)\}', read(MODULE / "tests/test_type_adapter.c"))
        registration = re.search(r"foreach\(type_case ([^)]+)\)", cmake)
        self.assertIsNotNone(registration)
        self.assertEqual(registration.group(1).split(), [name for name, _ in cases])
        self.assertEqual(len(cases), 3)
        adapter = read(MODULE / "src/type_adapter.c")
        self.assertIn("zy_type_from_name(name, strlen(name), &shared)", adapter)
        self.assertIn("zy_type_coerce_literal(shared, value, out)", adapter)
        self.assertIn("zy_type_coerce(shared, value, out)", adapter)
        protocol = read(MODULE / "include/zyron/type_protocol.h")
        self.assertNotRegex(protocol, r"\bZY_TYPE_[A-Z_]+")
        self.assertNotRegex(protocol, r"\bzy_type_(name|from_name)\b")
        self.assertIn("PRIVATE src/type_adapter.c", cmake)

    def test_umed_adapter_contract(self):
        cmake = read(MODULE / "CMakeLists.txt")
        registration = re.search(r"foreach\(umed_case ([^)]+)\)", cmake)
        self.assertIsNotNone(registration)
        runner = read(MODULE / "tests/test_umed_adapter.c")
        cases = re.findall(r'\{"(umed_[a-z_]+)", (test_\w+)\}', runner)
        self.assertEqual(registration.group(1).split(), [name for name, _ in cases])
        self.assertEqual(len(cases), 6)
        source = read(MODULE / "src/umed_adapter.c")
        for call in ("zy_class_new", "zy_class_define", "zy_gc_retain", "zy_gc_release",
                     "zy_class_factory_create", "zy_class_mro_at", "zy_class_metaclass",
                     "zy_class_set_metaclass"):
            self.assertIn(call + "(", source)
        self.assertNotIn("struct ZyClass {", source)
        self.assertIn('target_sources(zyron_metaclasses PRIVATE src/umed_adapter.c)', cmake)
        self.assertIn('ZYRON_REAL_UMED_TEST=1', cmake)

    def test_async_rescue_registration(self):
        cmake = read(MODULE / "CMakeLists.txt")
        registration = re.search(r"foreach\(async_case ([^)]+)\)", cmake)
        self.assertIsNotNone(registration)
        runner = read(MODULE / "tests/test_async_rescue.c").split("int main(int argc, char **argv)", 1)[1]
        cases = re.findall(r'"(async_[a-z_]+)"', runner)
        self.assertEqual(set(registration.group(1).split()), set(cases))
        self.assertEqual(len(set(cases)), 9)
        self.assertIn("PRIVATE src/async_rescue.c", cmake)
        source = read(MODULE / "src/async_rescue.c")
        self.assertIn("zy_call_unwind(", source)
        self.assertIn("ZY_ERROR_CANCELLED", source)
        self.assertIn("ZY_ERROR_INTERNAL", source)


if __name__ == "__main__":
    unittest.main()
