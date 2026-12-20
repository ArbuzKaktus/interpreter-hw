"""Run the external L0 regression cases against a built interpreter."""

import argparse
import json
import platform
import subprocess
import unittest
from pathlib import Path
from tempfile import TemporaryDirectory


LOOP = [
    {"CONST": 0}, {"ST": "x"}, {"JMP": "test"},
    {"LABEL": "body"}, {"LD": "x"}, "WRITE",
    {"LD": "x"}, {"CONST": 1}, {"BINOP": "+"}, {"ST": "x"},
    {"LABEL": "test"}, {"LD": "x"}, {"CONST": 10}, {"BINOP": "<"}, {"JNZ": "body"},
]


def seq(left, right):
    return {"seq": {"left": left, "right": right}}


X, ZERO = {"var": "x"}, {"const": 0}
BRANCH = {
    "if": {
        "cond": {"binop": "==", "left": X, "right": ZERO},
        "then": {"write": ZERO},
        "else": "skip",
    }
}
AST = seq(
    seq({"assn": {"dst": "x", "src": {"const": 1}}}, {"assn": {"dst": "x", "src": ZERO}}),
    seq(BRANCH, {"write": X}),
)

LIST_OUTPUT = (
    "".join(f'"cons ("\n{i}\n", "\n' for i in range(1, 6))
    + '"nil"\n' + '")"\n' * 5
)
CASES = [
    # Source, --input, exact stdout
    ("03-increment.l0", "4", "5\n"),
    ("04-assign.l0", None, "1\n"),
    ("05-stacks.l0", None, '[26, "NEVER USE THIS VALUE IT IS NIL"]\n'),
    ("06-expression.l0", None, "19\n"),
    ("06b-input.l0", '[2, "-", [1, "a"], [0, 3]],[1, ["a", 8], [0]]', "5\n"),
    ("07-write.l0", None, "1\n"),
    ("08-list.l0", None, LIST_OUTPUT),
    ("listRev.l0", "{1, 2, 3}", "{3, 2, 1}\n"),
    ("listRev.l0", "{}", "{}\n"),
    ("string.l0", '[1, "a", [2]]', '"[array [1, a, array [2]]]"\n'),
    ("11-switch.l0", "0", "1\n"),
    ("12-global.l0", None, "7\n"),
    ("13-assembly.l0", None, ""),
]


class Regressions(unittest.TestCase):
    def run_command(self, *command, stdin="", error=None):
        result = subprocess.run(command, input=stdin, text=True, capture_output=True, timeout=10)
        self.assertEqual(result.returncode, 1 if error else 0, f"{command}: {result.stderr}")
        if error:
            self.assertEqual(result.stdout, "")
            self.assertTrue(result.stderr.startswith("Error:"), result.stderr)
            self.assertIn(error, result.stderr)
        else:
            self.assertEqual(result.stderr, "")
        return result.stdout

    def check_program(self, source, values, expected):
        args = ["--input", values] if values is not None else []
        with self.subTest(source=source.name, values=values, mode="direct"):
            self.assertEqual(self.run_command(cli, source, *args), expected)
        with self.subTest(source=source.name, values=values, mode="SM"):
            sm = self.run_command(cli, "--emit-sm", source)
            self.assertIsInstance(json.loads(sm), list)
            self.assertEqual(self.run_command(cli, "--sm", *args, stdin=sm), expected)

    def test_01_loop(self):
        output = self.run_command(cli, "--sm", stdin=json.dumps(LOOP))
        self.assertEqual(output, "".join(f"{i}\n" for i in range(10)))

    def test_02_branch(self):
        with TemporaryDirectory() as tmp:
            source = Path(tmp) / "02.json"
            source.write_text(json.dumps(AST))
            self.check_program(source, None, "0\n0\n")

    def test_l0(self):
        for name, values, expected in CASES:
            self.check_program(cases / name, values, expected)

    @unittest.skipUnless(
        platform.system() == "Darwin" and platform.machine() == "arm64", "requires macOS arm64"
    )
    def test_13_assembly(self):
        with TemporaryDirectory() as tmp:
            source = Path(tmp) / "13-write.l0"
            body, brace, tail = (cases / "13-assembly.l0").read_text().rpartition("}")
            self.assertTrue(brace and not tail.strip())
            source.write_text(body + "\nwrite(z)\n}\n")
            asm = source.with_suffix(".s")
            binary = source.with_suffix("")
            asm.write_text(self.run_command(cli, "--emit-asm", source))
            self.run_command("clang", "-arch", "arm64", asm, "-o", binary)
            self.assertEqual(self.run_command(binary), "42\n")

    def test_cli_errors(self):
        self.run_command(cli, "--input", error="--input")
        self.run_command(cli, "--sm", stdin='["READ", "WRITE"]', error="not enough input")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path)
    parser.add_argument("cases", type=Path)
    options = parser.parse_args()
    cli, cases = options.executable.resolve(), options.cases
    if not cli.is_file() or not cases.is_dir():
        parser.error("expected an interpreter file and a case directory")
    unittest.main(argv=[parser.prog], verbosity=2)
