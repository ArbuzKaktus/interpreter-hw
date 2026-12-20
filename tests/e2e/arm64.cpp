#include "process.h"

namespace {

struct Arm64Case {
  const char* name;
  const char* input;
  int status;
};

class Arm64Test : public ProcessTest,
                  public ::testing::WithParamInterface<Arm64Case> {};

TEST_P(Arm64Test, EmitAssembleAndRun) {
  // CLI --emit-asm читает L0 через Lexer и Parser либо JSON AST через LoadProgram.
  // CompileAst, CompileVisitor (NodeVisitor) и WriteSm переводят AST через IR в SM.
  // Для полученного или готового SM генератор EmitArm64 загружает IR через LoadSm.
  // Эталоны result-output.s получены через --emit-asm на коммите fd971b8
  // и проверены вручную. Собираем новый листинг через clang и запускаем программу.
  // Вывод и статус рассчитаны по исходникам. При успешном WRITE статус равен 0.
  // arithmetic (13-assembly.l0) без WRITE возвращает значение z = (3 + 4) * 6 = 42.
  // loop (01-sm-loop) печатает x от 0 до 9, пока x < 10.
  // frame (tests/sm/open_frame.json) печатает разность 7 - 2, глобальную x = 11,
  // число 100 со стека и новое значение первого параметра 42.
  // remainder (tests/sm/arm64.cmake) печатает -2, так как -17 = (-3) * 5 - 2.
  // division_by_zero (tests/division_by_zero.json) при 1 / 0 выходит до WRITE с кодом 1.
  const auto& param = GetParam();
  const auto dir = data / "arm64" / param.name;
  const auto assembly = temp / "program.s";
  const auto program = temp / "program";
  const auto output = temp / "stdout.txt";

  const auto input = dir / param.input;
  ASSERT_EQ(Run(interpreter, {"--emit-asm", input.string()}, assembly), 0)
      << Read(temp / "stderr.txt");
  ASSERT_EQ(Read(assembly), Read(dir / "result-output.s"));
  ASSERT_EQ(Run(compiler,
                {"-arch", "arm64", assembly.string(), "-o", program.string()},
                output), 0)
      << Read(temp / "stderr.txt");
  EXPECT_EQ(Run(program, {}, output), param.status) << Read(temp / "stderr.txt");
  EXPECT_EQ(Read(output), Read(dir / "runtime.txt"));
}

INSTANTIATE_TEST_SUITE_P(
    Programs, Arm64Test,
    ::testing::Values(Arm64Case{"arithmetic", "input.l0", 42},
                      Arm64Case{"loop", "input.json", 0},
                      Arm64Case{"frame", "input.json", 0},
                      Arm64Case{"remainder", "input.json", 0},
                      Arm64Case{"division_by_zero", "input.json", 1}),
    [](const ::testing::TestParamInfo<Arm64Case>& info) { return info.param.name; });

}
