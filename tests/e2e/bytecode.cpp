#include "process.h"

#include <map>
#include <nlohmann/json.hpp>

namespace {

using Json = nlohmann::json;

Json ResolveLabels(const Json& program) {
  if (!program.is_array()) throw std::runtime_error("Expected SM array");
  std::map<std::string, std::size_t> labels;
  auto code = Json::array();
  for (const auto& instruction : program) {
    if (instruction.size() == 1 && instruction.contains("LABEL")) {
      if (!labels.emplace(instruction.at("LABEL").get<std::string>(), code.size()).second)
        throw std::runtime_error("Duplicate label");
    } else {
      code.push_back(instruction);
    }
  }
  for (auto& instruction : code) {
    for (auto jump : {"JMP", "JZ", "JNZ"}) {
      if (instruction.contains(jump))
        instruction[jump] = labels.at(instruction.at(jump).get<std::string>());
    }
  }
  return code;
}

struct Example {
  std::string name;
  std::string input;
  std::string expected;
};

class Bytecode : public ProcessTest, public testing::WithParamInterface<Example> {};

TEST_P(Bytecode, MatchesPlaygroundAndExecutes) {
  // CLI, парсер L0, CompileVisitor, IR, SM writer, загрузчик SM и VM.
  // Сравниваем команды с экспортом преподавателя по адресам переходов.
  // Арифметика и ввод проверяют порядок операндов, if и циклы выбирают
  // нужную ветку, а структуры сохраняют порядок элементов и изменения.
  // Обе версии байткода должны дать независимо заданный вывод примера.
  const auto& example = GetParam();
  const auto folder = data / "bytecode" / example.name;
  const auto actual = temp / "output.json";
  const auto reference = folder / "result-output.json";
  ASSERT_EQ(Run(interpreter, {"--emit-sm", (folder / "input.l0").string()}, actual), 0)
      << Read(temp / "stderr.txt");
  EXPECT_EQ(ResolveLabels(Json::parse(Read(actual))),
            ResolveLabels(Json::parse(Read(reference))));
  for (const auto& code : {actual, reference}) {
    SCOPED_TRACE(code.string());
    auto output = temp / "output.txt";
    ASSERT_EQ(Run(interpreter, {"--sm", code.string(), "--input", example.input}, output), 0)
        << Read(temp / "stderr.txt");
    EXPECT_EQ(Read(output), example.expected);
  }
}

INSTANTIATE_TEST_SUITE_P(Teacher, Bytecode, testing::Values(
    Example{"Arithmetic", "", "15\n"}, Example{"Read", "5", "7\n"},
    Example{"Branch", "0", "1\n"}, Example{"Branch", "9", "2\n"},
    Example{"Loop", "", "0\n1\n"}, Example{"DoWhile", "", "3\n2\n1\n"},
    Example{"Compound", "", "8\n"}, Example{"String", "", "3\n"},
    Example{"Array", "", "[5, 6]\n"}, Example{"Index", "", "7\n"},
    Example{"Sexp", "", "Pair (1, 2)\n"}, Example{"List", "", "{1, 2}\n"}),
    [](const testing::TestParamInfo<Example>& info) {
      return info.param.name + info.param.input;
    });

TEST_F(ProcessTest, ShortCircuitSkipsDivisionByZero) {
  // CLI, парсер, CompileVisitor, SM writer, загрузчик SM и VM.
  // У преподавателя BINOP вычисляет правый операнд даже при ложном левом.
  // Подтверждаем деление на ноль в исходном эталоне и проверяем отдельно
  // исправленный вариант с JZ, который пропускает деление и печатает 0.
  const auto folder = data / "bytecode" / "ShortCircuit";
  const auto output = temp / "output.json";
  ASSERT_EQ(Run(interpreter, {"--sm", (folder / "result-output.json").string()},
                temp / "reference.txt"), 1);
  EXPECT_NE(Read(temp / "stderr.txt").find("division by zero"), std::string::npos);
  ASSERT_EQ(Run(interpreter, {"--emit-sm", (folder / "input.l0").string()}, output), 0);
  EXPECT_EQ(ResolveLabels(Json::parse(Read(output))),
            ResolveLabels(Json::parse(Read(folder / "corrected.json"))));
  ASSERT_EQ(Run(interpreter, {"--sm", output.string()}, temp / "output.txt"), 0);
  EXPECT_EQ(Read(temp / "output.txt"), "0\n");
}

}
