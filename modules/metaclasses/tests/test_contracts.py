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
        spec = section(read(ROOT / "docs/LANGUAGE_SPEC.md"),
                       "### 12.2 ", "### 12.3 ")
        documented = re.findall(r"^\| (\w+(?:Error|Iteration)) \|", spec, re.M)
        source = section(read(MODULE / "src/diagnostic.c"),
                         "const char *zy_error_fault_name(", "const char *zy_error_phase_name(")
        mapping = re.findall(r'case (ZY_ERROR_\w+): return "(\w+)";', source)
        self.assertEqual(len(documented), 16)
        self.assertEqual(len(mapping), 16)
        self.assertEqual(len(set(documented)), 16)
        self.assertEqual(len({code for code, _ in mapping}), 16)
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
        declared = re.findall(r"\bZY_TYPE_([A-Z]+)", header)
        source = section(read(MODULE / "src/type_protocol.c"), "names[] = {", "};")
        implemented = re.findall(r'"([a-z]+)"', source)
        self.assertEqual(len(documented), 21)
        self.assertEqual(len(set(documented)), 21)
        self.assertEqual(documented, implemented)
        self.assertEqual(declared, ["INVALID"] + [name.upper() for name in implemented])

    def test_ctest_suite_matches_test_runner(self):
        cmake = read(MODULE / "CMakeLists.txt")
        registration = re.search(r"foreach\(case ([^)]+)\)", cmake)
        self.assertIsNotNone(registration)
        declared = registration.group(1).split()
        runner = section(read(MODULE / "tests/test_metaclasses.c"),
                         "int main(int argc, char **argv)", "unsigned count")
        cases = re.findall(r'\{"([a-z_]+)", (test_\w+)\}', runner)
        self.assertEqual(declared, [name for name, _ in cases])
        self.assertEqual(len(set(declared)), 6)
        for _, function in cases:
            self.assertRegex(read(MODULE / "tests/test_metaclasses.c"),
                             r"static bool " + function + r"\(void\)")


if __name__ == "__main__":
    unittest.main()
