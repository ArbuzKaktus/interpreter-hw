#include "process.h"

#include <sstream>
#include <string>
#include <vector>

namespace {

enum class Format { L0, Ast, Sm };

struct ExecutionCase {
  std::string name;
  Format format = Format::L0;
  std::string error{};
};

class ExecutionTest : public ProcessTest,
                      public ::testing::WithParamInterface<ExecutionCase> {};

TEST_P(ExecutionTest, DirectAndStackMachine) {
  // E2E для CLI, лексера и парсера L0 или загрузчика JSON, AST, NodeVisitor
  // (InterpreterVisitor и CompileVisitor), IR, записи и загрузки SM, VM и ввода-вывода.
  // Сверяем прямой запуск и --emit-sm с последующим --sm с одним эталоном.
  // 01 уже в SM, поэтому проверяем автоопределение и --sm. Цикл с условием x < 10
  // печатает числа от 0 до 9. В AST 02 после x = 0 ветка и write(x) дают по нулю.
  // 03 увеличивает введённое 4 до 5, 04 выводит присвоенную x единицу.
  // 05 оставляет на стеке 2 + 3 * 8 = 26 и маркер конца.
  // 06 вычисляет 4 * 5 + (0 - 1) = 19, 06b читает дерево и среду для 8 - 3 = 5.
  // 07 печатает 1, 08 для пяти элементов выводит пять cons, nil и пять скобок.
  // 09 переносит головы в начало результата, получая {3, 2, 1} или {} для {}.
  // 10 обходит массивы в обёртке [smth] и строит строку [array [1, a, array [2]]].
  // В 11 вторая ветка меняет b на 1, в 12 созданная в case переменная c хранит 7.
  // В 13 без write вывода нет, с write(z) виден результат (3 + 4) * 6 = 42.
  // recursive вычисляет 2 + 3 * 8 = 26 по дереву. В scope два вызова step
  // увеличивают глобальную x до 11 и 12, дают в сумме 23 и не меняют параметр 2.
  // В early-return возврат головы 8 или 0 для {} пропускает write(99).
  // short-circuit пропускает деление на ноль (0 и 1), cycles проверяет равенство
  // циклических массивов до и после изменения второго элемента (1 и 0).
  // Ждём код 1, пустой stdout и причину в stderr при делении на ноль, индексе 1
  // при длине 1, нехватке второго ввода, отсутствии ветки для 2 и вызове id без x.
  const auto& test = GetParam();
  const auto dir = data / "execution" / test.name;
  const auto source = dir / (test.format == Format::L0 ? "input.l0" : "input.json");
  const auto expected = Read(dir / "result-output.txt");
  std::vector<std::string> args;
  if (fs::exists(dir / "args.txt")) {
    std::istringstream lines(Read(dir / "args.txt"));
    for (std::string line; std::getline(lines, line);) args.push_back(line);
  }

  auto check = [&](const fs::path& program, bool sm) {
    SCOPED_TRACE(sm ? "--sm" : "direct");
    auto command = args;
    if (sm) command.push_back("--sm");
    command.push_back(program.string());
    const auto output = temp / (sm ? "sm.txt" : "direct.txt");
    const int code = Run(interpreter, command, output);
    const auto error = Read(temp / "stderr.txt");
    EXPECT_EQ(code, test.error.empty() ? 0 : 1) << error;
    EXPECT_EQ(Read(output), expected);
    if (test.error.empty()) {
      EXPECT_TRUE(error.empty()) << error;
    } else {
      EXPECT_TRUE(error.starts_with("Error:")) << error;
      EXPECT_TRUE(error.contains(test.error)) << error;
    }
  };

  check(source, false);
  auto sm = source;
  if (test.format != Format::Sm) {
    sm = temp / "program.json";
    ASSERT_EQ(Run(interpreter, {"--emit-sm", source.string()}, sm), 0)
        << Read(temp / "stderr.txt");
    EXPECT_EQ(Read(temp / "stderr.txt"), "");
  }
  check(sm, true);
}

TEST_F(ProcessTest, ReturnSurvivesJsonRoundTrip) {
  // CLI, Lexer, Parser, JsonVisitor, загрузчик AST и InterpreterVisitor.
  // После преобразования в JSON обе ветки switch должны выйти из first
  // до write(99). В обоих режимах получаем голову 8 и ноль за пустой return.
  const auto dir = data / "execution" / "early-return";
  const auto json = temp / "input.json";
  const auto output = temp / "output.txt";
  ASSERT_EQ(Run(interpreter, {"--emit-json", (dir / "input.l0").string()}, json), 0)
      << Read(temp / "stderr.txt");
  for (bool dynamic : {false, true}) {
    SCOPED_TRACE(dynamic);
    std::vector<std::string> args{json.string()};
    if (dynamic) args.push_back("--dynamic-scope");
    ASSERT_EQ(Run(interpreter, args, output), 0) << Read(temp / "stderr.txt");
    EXPECT_EQ(Read(output), Read(dir / "result-output.txt"));
  }
}

const ExecutionCase cases[] = {
    {"01-sm-loop", Format::Sm},
    {"02-sm-compiler", Format::Ast},
    {"03-increment"},
    {"04-assign"},
    {"05-stacks"},
    {"06-expression"},
    {"06b-input"},
    {"07-write"},
    {"08-list"},
    {"09-reverse"},
    {"09-empty"},
    {"10-string"},
    {"11-switch"},
    {"12-global"},
    {"13-assembly"},
    {"13-value"},
    {"recursive"},
    {"scope"},
    {"early-return"},
    {"short-circuit"},
    {"cycles"},
    {"division", Format::L0, "division by zero"},
    {"bounds", Format::L0, "index 1 is out of bounds"},
    {"missing-input", Format::L0, "not enough input values"},
    {"match", Format::L0, "match failure on 2"},
    {"arity", Format::L0, "wrong number of arguments for id"},
};

INSTANTIATE_TEST_SUITE_P(
    Execution, ExecutionTest, ::testing::ValuesIn(cases),
    [](const ::testing::TestParamInfo<ExecutionCase>& info) {
      auto name = info.param.name;
      std::erase(name, '-');
      return name;
    });

}
