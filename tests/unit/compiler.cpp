#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <cstdint>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "compiler/ast_compiler.h"
#include "interpreter/interpreter_visitor.h"
#include "ir/ir.h"
#include "parser/lexer/Lexer.h"
#include "parser/parser/Parser.h"
#include "sm/sm_loader.h"
#include "sm/sm_writer.h"
#include "vm/vm.h"

namespace {

using nlohmann::json;
using ir::BinaryOp;
using ir::Location;
using ir::PatternKind;

StmtPtr Parse(std::string_view source) {
  return Parser(Lexer(source).Tokenize()).Parse();
}

std::string DumpIr(const ir::Program& program) {
  std::ostringstream output;
  ir::Dump(program, output);
  return output.str();
}

TEST(CompileVisitorTest, StoresIncrementBackToReadVariable) {
  // Lexer, Parser и CompileVisitor → IR. После read(a) и a = a + 1
  // запись и повторная загрузка должны обращаться к той же переменной a.
  const auto ast = Parse("{ read(a); a = a + 1; write(a) }");
  CompileVisitor visitor(AstTarget::kStackMachine, false);
  EXPECT_EQ(DumpIr(visitor.Compile(*ast, true)),
            "0: read \"a\"\n1: load \"a\"\n2: push 1\n3: binary +\n"
            "4: store \"a\"\n5: load \"a\"\n6: write\n7: end\n");
}

TEST(CompileVisitorTest, PatchesBothIfExits) {
  // Lexer, Parser и CompileVisitor → IR. Ноль ведёт к else на позиции 5,
  // а после первой записи переход на 7 пропускает вторую ветку.
  const auto ast = Parse("{ if (x) write(1) else write(2); write(x) }");
  const auto code = CompileAst(ast, AstTarget::kStackMachine);
  ASSERT_EQ(code.size(), 9u);
  const auto branch = std::get<ir::Branch>(code[1]);
  EXPECT_FALSE(branch.when_true);
  EXPECT_EQ(branch.target, 5u);
  EXPECT_EQ(std::get<ir::Jump>(code[4]).target, 7u);
  EXPECT_EQ(std::get<ir::Push>(code[5]).value, 2);
  EXPECT_EQ(std::get<ir::Load>(code[7]).name, "x");
}

TEST(CompileVisitorTest, WhileTestsConditionBeforeFirstIteration) {
  // Lexer, Parser и CompileVisitor → IR. Для SM вход ведёт к проверке,
  // а в режиме интерпретатора проверка стоит первой и ноль завершает цикл.
  const auto ast = Parse("{ while (x) write(x) }");
  EXPECT_EQ(DumpIr(CompileAst(ast, AstTarget::kStackMachine)),
            "0: jump 3\n1: load \"x\"\n2: write\n3: load \"x\"\n"
            "4: branch_true 1\n5: end\n");
  EXPECT_EQ(DumpIr(CompileAst(ast, AstTarget::kInterpreter)),
            "0: load \"x\"\n1: branch_false 5\n2: load \"x\"\n"
            "3: write\n4: jump 0\n5: end\n");
}

TEST(CompileVisitorTest, AllocatesSeparateLocalAndParameterSlots) {
  // Lexer, Parser и CompileVisitor → IR. У f один локальный слот и два
  // параметра. Ввод идёт в локальный слот 0, вычитается параметр 1.
  const auto ast = Parse("{ fun f(a,b) { var x; read(x); return x - b } }");
  const auto code = CompileAst(ast, AstTarget::kStackMachine);
  ASSERT_GE(code.size(), 8u);
  const auto frame = std::get<ir::OpenFrame>(code[1]);
  EXPECT_EQ(frame.locals, 1u);
  EXPECT_EQ(frame.parameters, 2u);
  EXPECT_TRUE(std::holds_alternative<ir::ReadStack>(code[4]));
  const auto& store = std::get<ir::Store>(code[5]);
  EXPECT_EQ(store.location, Location::Local);
  EXPECT_EQ(store.index, 0u);
  const auto& load = std::get<ir::Load>(code[7]);
  EXPECT_EQ(load.location, Location::Parameter);
  EXPECT_EQ(load.index, 1u);
  EXPECT_EQ(std::get<ir::Function>(code.back()).entry, 1u);
}

TEST(CompileVisitorTest, RejectsCallThroughShadowingParameter) {
  // Lexer, Parser и CompileVisitor → IR. Параметр f скрывает функцию f,
  // поэтому компилятор SM должен отклонить вызов ещё до запуска.
  const auto ast = Parse("{ fun f() { return 1 } fun g(f) { return f() } }");
  EXPECT_THROW(CompileAst(ast, AstTarget::kStackMachine), std::runtime_error);
}

TEST(CompileVisitorTest, RejectsReturnOutsideFunctionBeforeCompilingValue) {
  // Lexer, Parser и CompileVisitor. В обоих режимах return вне функции
  // отклоняется даже в недостижимой ветке и до проверки числа на int32.
  for (const auto* source : {"{ return }", "{ return 1 }",
                             "{ fun f() {} if (0) return 2147483648 }"}) {
    const auto ast = Parse(source);
    for (const auto target : {AstTarget::kInterpreter, AstTarget::kStackMachine}) {
      try {
        CompileAst(ast, target, true);
        FAIL() << source;
      } catch (const std::runtime_error& error) {
        EXPECT_STREQ(error.what(), "return outside function");
      }
    }
  }
}

TEST(CompileVisitorTest, ChecksConstantsOnlyWhenRequested) {
  // Lexer, Parser и CompileVisitor → IR. Число 2^31 помещается в int64,
  // но проверка знакового int32 должна отклонить его при компиляции.
  const auto ast = Parse("{ write(2147483648) }");
  const auto code = CompileAst(ast);
  ASSERT_EQ(code.size(), 2u);
  EXPECT_EQ(std::get<ir::Push>(code.front()).value, 2147483648LL);
  EXPECT_THROW(CompileAst(ast, AstTarget::kInterpreter, true), std::runtime_error);
}

TEST(IrTest, DistinguishesOperatorFamilies) {
  // IR. Остаток относится к арифметике, <= к сравнениям, а логическое
  // ИЛИ записывается как !! и не входит ни в одну из этих групп.
  EXPECT_EQ(ir::FindBinaryOp("%"), BinaryOp::kRem);
  EXPECT_TRUE(ir::IsArithmetic(BinaryOp::kRem));
  EXPECT_FALSE(ir::IsComparison(BinaryOp::kRem));
  EXPECT_EQ(ir::FindBinaryOp("<="), BinaryOp::kLe);
  EXPECT_TRUE(ir::IsComparison(BinaryOp::kLe));
  EXPECT_FALSE(ir::IsArithmetic(BinaryOp::kLe));
  EXPECT_EQ(ir::Symbol(BinaryOp::kOr), "!!");
  EXPECT_EQ(ir::FindBinaryOp("!!"), BinaryOp::kOr);
  EXPECT_FALSE(ir::IsArithmetic(BinaryOp::kOr));
  EXPECT_FALSE(ir::IsComparison(BinaryOp::kOr));
  EXPECT_FALSE(ir::FindBinaryOp("||"));
}

TEST(IrTest, DumpsAddressesAndTaggedPattern) {
  // IR. Одинаковые индексы локальной переменной и параметра относятся
  // к разным областям кадра, а образец пары требует тег Pair и два поля.
  EXPECT_EQ(DumpIr({ir::OpenFrame{1, 1}, ir::Load{"x", false, Location::Parameter},
                    ir::Store{"x", Location::Local},
                    ir::PatternTest{PatternKind::kTag, "Pair", 2}}),
            "0: open_frame 1 1\n1: load parameter 0\n2: store local 0\n"
            "3: patt tag \"Pair\" 2\n4: end\n");
}

TEST(SmWriterTest, ExpandsReadAndBooleanConversion) {
  // IR и SM writer. Именованный ввод требует READ и ST, а сравнение
  // с нулём превращает любое ненулевое значение в единицу.
  const auto sm = WriteSm({ir::Read{"a"}, ir::Load{"a"}, ir::ToBool{}, ir::Write{}});
  EXPECT_EQ(sm, json::parse(R"(["READ",{"ST":"a"},{"LD":"a"},
                               {"CONST":0},{"BINOP":"!="},"WRITE"])"));
}

TEST(SmWriterTest, ResolvesJumpChainToSharedEndLabel) {
  // IR и SM writer. Обе ветки через цепочку JMP ведут в конец.
  // Переходы к следующей инструкции избыточны, метка нужна одна.
  const auto sm = WriteSm({ir::Branch{2, false}, ir::Branch{3, true},
                           ir::Jump{3}, ir::Jump{4}});
  EXPECT_EQ(sm, json::parse(R"([{"JZ":"L_4"},{"JNZ":"L_4"},{"LABEL":"L_4"}])"));
}

TEST(SmWriterTest, EncodesFrameAndCall) {
  // IR и SM writer. Метка входа f указывает на OPEN_FRAME, а адреса
  // параметра и локальной переменной сохраняют вид слота даже при индексе 0.
  const auto sm = WriteSm({ir::Jump{5}, ir::OpenFrame{1, 1},
                           ir::Load{"a", false, Location::Parameter},
                           ir::Store{"b", Location::Local}, ir::Return{},
                           ir::Function{"f", {"a"}, 1}, ir::Push{7},
                           ir::Call{"f", 1}});
  EXPECT_EQ(sm, json::parse(R"([
    {"JMP":"L_5"},{"LABEL":"L_1"},{"OPEN_FRAME":{"locals":1,"parameters":1}},
    {"LD":{"parameter":0}},{"ST":{"local":0}},"RETURN",{"LABEL":"L_5"},
    {"FUNCTION":{"name":"f","parameters":["a"],"entry":"L_1"}},
    {"CONST":7},{"CALL":{"name":"f","arity":1}}
  ])"));
}

TEST(SmWriterTest, EncodesPatternOperands) {
  // IR и SM writer, 6б. Для типа достаточно имени, а для конструктора
  // cons нужны и имя, и число полей. Отказ сопоставления кодируется как MF.
  const auto sm = WriteSm({ir::PatternTest{PatternKind::kArray, {}},
                           ir::PatternTest{PatternKind::kTag, "cons", 2},
                           ir::MatchFailure{}});
  EXPECT_EQ(sm, json::parse(R"([{"PATT":"array"},
            {"PATT":{"tag":{"name":"cons","length":2}}},"MF"])"));
}

TEST(SmWriterTest, RejectsUnrepresentableInstructions) {
  // IR и SM writer. У программы из одной команды нет адреса 2,
  // у LD нет значения по умолчанию, а CONST ограничен знаковым int32.
  EXPECT_THROW(WriteSm({ir::Jump{2}}), std::logic_error);
  EXPECT_THROW(WriteSm({ir::Load{"x", true}}), std::logic_error);
  EXPECT_THROW(WriteSm({ir::Push{2147483648LL}}), std::runtime_error);
}

TEST(SmLoaderTest, ResolvesLabelsAndPreservesSourceIndices) {
  // SM loader → IR. Метки не занимают команд, поэтому начало имеет
  // адрес 0, конец 4, а индексы для диагностики учитывают обе метки начала.
  const auto code = LoadSm(json::parse(R"([
    {"LABEL":"start"},{"LABEL":"again"},"READ",{"JZ":"end"},
    {"JNZ":"again"},{"JMP":"start"},{"LABEL":"end"}
  ])"));
  EXPECT_EQ(code.source_indices, (std::vector<std::size_t>{2, 3, 4, 5}));
  EXPECT_EQ(DumpIr(code.instructions),
            "0: read\n1: branch_false 4\n2: branch_true 0\n3: jump 0\n4: end\n");
}

TEST(SmLoaderTest, ReportsOriginalIndexForInvalidLabels) {
  // SM loader → IR. Повторное объявление ошибочно на второй метке,
  // а ссылка вперёд без определения должна указывать на сам JMP.
  for (const auto& [source, message] : {
           std::pair{R"([{"LABEL":"a"},{"LABEL":"a"}])",
                     "SM instruction 1: duplicate label: a"},
           std::pair{R"([{"LABEL":"a"},{"JMP":"b"},"READ"])",
                     "SM instruction 1: unknown label: b"}}) {
    try {
      LoadSm(json::parse(source));
      FAIL() << source;
    } catch (const std::runtime_error& error) {
      EXPECT_STREQ(error.what(), message);
    }
  }
}

TEST(SmLoaderTest, ValidatesFunctionEntryAndParameterCount) {
  // SM loader → IR. Метка body ведёт к кадру с одним параметром.
  // При другом числе параметров или отсутствии OPEN_FRAME загрузка невозможна.
  auto sm = json::parse(R"([
    {"FUNCTION":{"name":"f","parameters":["x"],"entry":"body"}},
    {"LABEL":"body"},{"OPEN_FRAME":{"locals":2,"parameters":1}},
    {"LD":{"parameter":0}},{"ST":{"local":1}},"RETURN"
  ])");
  const auto code = LoadSm(sm);
  EXPECT_EQ(DumpIr(code.instructions),
            "0: function \"f\" 1 \"x\"\n1: open_frame 2 1\n2: load parameter 0\n"
            "3: store local 1\n4: return\n5: end\n");
  sm[2]["OPEN_FRAME"]["parameters"] = 2;
  EXPECT_THROW(LoadSm(sm), std::runtime_error);
  sm[2] = "READ";
  EXPECT_THROW(LoadSm(sm), std::runtime_error);
}

class InvalidSmOperandTest : public testing::TestWithParam<const char*> {};

TEST_P(InvalidSmOperandTest, RejectsInvalidOperand) {
  // SM loader → IR. CONST превышает int32, индекс local отрицателен,
  // у ST сразу два адреса, у PATT отрицательное число полей, а у CALL
  // дробное число аргументов. Каждая команда должна быть отклонена.
  const auto sm = json::array({json::parse(GetParam())});
  EXPECT_THROW(LoadSm(sm), std::runtime_error);
}

INSTANTIATE_TEST_SUITE_P(
    SmLoader, InvalidSmOperandTest,
    testing::Values(R"({"CONST":2147483648})", R"({"LD":{"local":-1}})",
                    R"({"ST":{"local":0,"parameter":0}})",
                    R"({"PATT":{"tag":{"name":"Node","length":-1}}})",
                    R"({"CALL":{"name":"f","arity":1.5}})"));

std::string RunVm(const ir::Program& code, runtime::Input input = {},
                  IntegerMode mode = IntegerMode::kWrapping32) {
  std::ostringstream output;
  Execute(code, input, output, mode);
  return output.str();
}

void ExpectVmError(const ir::Program& code, std::size_t pc, const char* message) {
  try {
    RunVm(code);
    FAIL() << "Expected ExecutionError at " << pc;
  } catch (const ExecutionError& error) {
    EXPECT_EQ(error.pc(), pc);
    EXPECT_STREQ(error.what(), message);
  }
}

TEST(VmTest, ReadsInOrderAndPopsRightOperandFirst) {
  // IR и VM. READ берёт 8 и 3 по порядку, DUP сохраняет копию 3.
  // После её вывода вычитание даёт 8 − 3 = 5, DROP убирает лишнюю копию.
  runtime::Input input;
  input.values = {std::int64_t{8}, std::int64_t{3}};
  EXPECT_EQ(RunVm({ir::Read{"x"}, ir::Load{"x"}, ir::ReadStack{}, ir::Dup{},
                   ir::Write{}, ir::Binary{BinaryOp::kSub}, ir::Dup{},
                   ir::Drop{}, ir::Write{}}, input),
            "3\n5\n");
}

TEST(VmTest, JumpsToConditionAndLoopsWhileNonzero) {
  // IR и VM. Как в 01-sm-loop, JMP сначала проверяет x < 10.
  // JNZ возвращает к выводу до тех пор, пока x не станет равен 10.
  const ir::Program code{
      ir::Push{0}, ir::Store{"x"}, ir::Jump{9},
      ir::Load{"x"}, ir::Write{}, ir::Load{"x"}, ir::Push{1},
      ir::Binary{BinaryOp::kAdd}, ir::Store{"x"},
      ir::Load{"x"}, ir::Push{10}, ir::Binary{BinaryOp::kLt}, ir::Branch{3, true}};
  EXPECT_EQ(RunVm(code), "0\n1\n2\n3\n4\n5\n6\n7\n8\n9\n");
}

TEST(VmTest, ConsumesConditionOnBothBranchPaths) {
  // IR и VM. Первый JZ пропускает DROP, второй продолжает выполнение.
  // Оба снимают условие, поэтому WRITE получает исходное число 7.
  EXPECT_EQ(RunVm({ir::Push{7}, ir::Push{0}, ir::Branch{4, false}, ir::Drop{},
                   ir::Push{1}, ir::Branch{7, false}, ir::Write{}}), "7\n");
}

TEST(VmTest, WrapsOnlyInStackMachineMode) {
  // IR и VM. Прибавление единицы к максимуму int32 меняет знак в SM,
  // а в режиме int64 результат 2^31 представим без переполнения.
  const ir::Program code{ir::Push{INT32_MAX}, ir::Push{1},
                         ir::Binary{BinaryOp::kAdd}, ir::Write{}};
  EXPECT_EQ(RunVm(code), "-2147483648\n");
  EXPECT_EQ(RunVm(code, {}, IntegerMode::kChecked64), "2147483648\n");
}

TEST(VmTest, ReturnsOnlyResultAboveCallerStack) {
  // IR и VM. Функция вычитает второй аргумент из первого и оставляет
  // временное число 99. RETURN убирает его, сохраняя результат 5 над 42.
  const ir::Program code{
      ir::Jump{8}, ir::OpenFrame{0, 2},
      ir::Load{"a", false, Location::Parameter, 0},
      ir::Load{"b", false, Location::Parameter, 1},
      ir::Binary{BinaryOp::kSub}, ir::SetResult{}, ir::Push{99}, ir::Return{},
      ir::Function{"sub", {"a", "b"}, 1}, ir::Push{42}, ir::Push{8},
      ir::Push{3}, ir::Call{"sub", 2}, ir::Write{}, ir::Write{}};
  EXPECT_EQ(RunVm(code), "5\n42\n");
}

TEST(VmTest, KeepsCallerStackBelowFrameBase) {
  // IR и VM. У функции без аргументов стек пуст, хотя вызывающий код
  // оставил число 9. Попытка снять его должна завершиться ошибкой на DROP.
  ExpectVmError({ir::Function{"f", {}, 3}, ir::Push{9}, ir::Call{"f", 0},
                 ir::OpenFrame{0, 0}, ir::Drop{}, ir::Return{}},
                4, "stack underflow");
}

TEST(VmTest, DistinguishesUninitializedAndInvalidSlots) {
  // IR и VM. В кадре есть один незаполненный локальный слот и нет
  // параметров. Чтение local 0 и parameter 0 даёт разные ошибки на позиции 1.
  ExpectVmError({ir::OpenFrame{1, 0}, ir::Load{"x", false, Location::Local}},
                1, "Local variable 0 is not initialized");
  ExpectVmError({ir::OpenFrame{1, 0}, ir::Load{"p", false, Location::Parameter}},
                1, "Parameter index 0 is out of bounds for size 0");
}

TEST(VmTest, ReportsFailingInstruction) {
  // IR и VM. Без ввода падает READ, без второго операнда падает BINOP,
  // а при двух операндах деление на ноль обнаруживается на третьей команде.
  ExpectVmError({ir::ReadStack{}}, 0, "not enough input values for READ");
  ExpectVmError({ir::Push{1}, ir::Binary{BinaryOp::kAdd}}, 1, "stack underflow");
  ExpectVmError({ir::Push{1}, ir::Push{0}, ir::Binary{BinaryOp::kDiv}},
                2, "division by zero");
}

TEST(VmTest, ChecksTagAndArityBeforeExtractingFields) {
  // IR и VM, 6б. У Node(7) одно поле. Другой тег и неверная арность
  // дают нули, точное совпадение даёт единицу и позволяет извлечь 7.
  EXPECT_EQ(RunVm({ir::Push{7}, ir::Sexp{"Node", 1}, ir::Dup{},
                   ir::PatternTest{PatternKind::kTag, "Leaf", 1}, ir::Write{},
                   ir::Dup{}, ir::PatternTest{PatternKind::kTag, "Node", 2},
                   ir::Write{}, ir::Dup{},
                   ir::PatternTest{PatternKind::kTag, "Node", 1},
                   ir::Write{}, ir::Push{0}, ir::Elem{}, ir::Write{}}),
            "0\n0\n1\n7\n");
}

void ExpectCompiledOutput(std::string_view source, std::string_view expected) {
  const auto ast = Parse(source);
  EXPECT_EQ(RunVm(CompileAst(ast), {}, IntegerMode::kChecked64), expected);
  EXPECT_EQ(RunVm(CompileAst(ast, AstTarget::kStackMachine)), expected);
}

TEST(CompilerEndToEndTest, ReturnsFromInnermostFunctionOnly) {
  // Lexer, Parser, CompileVisitor и VM. В обоих режимах inner возвращает 7,
  // outer прибавляет 1. Пустой return и общий эпилог дают 0 без вывода 99.
  ExpectCompiledOutput(R"({
    fun outer() {
      fun inner() { return 7; return 99 }
      return inner() + 1; write(99)
    }
    fun stop() { return; write(99) }
    fun empty() {}
    write(outer()); write(stop()); write(empty())
  })", "8\n0\n0\n");
}

TEST(CompilerEndToEndTest, ReturnsThroughSwitchAndNestedLoops) {
  // Lexer, Parser, CompileVisitor и VM. В обоих режимах return из case
  // возвращает 7 до шага for и проверки do while, поэтому i остаётся 0.
  ExpectCompiledOutput(R"({
    fun find() {
      do {
        for (i = 0; i < 1; i += 1) {
          switch (7) { case v -> if (v) return v }
        }
      } while (missing)
      return 99
    }
    write(find()); write(i)
  })", "7\n0\n");
}

void ExpectBoth(std::string_view source, std::string_view expected,
                runtime::Input input = {}) {
  const auto ast = Parse(source);
  auto ast_input = input;
  std::ostringstream output;
  ExecuteAst(ast, ast_input, output, IntegerMode::kWrapping32);
  EXPECT_EQ(output.str(), expected);
  const auto sm = WriteSm(CompileAst(ast, AstTarget::kStackMachine));
  EXPECT_EQ(RunVm(LoadSm(sm).instructions, input), expected);
}

TEST(CompilerEndToEndTest, IncrementsInputAndSkipsUnusedOperands) {
  // Lexer, Parser, InterpreterVisitor и CompileVisitor → IR → SM writer →
  // SM loader → VM. Ввод 4 после прибавления единицы даёт 5. Для && и !!
  // первые два результата известны слева, поэтому пропускаются missing и
  // деление на ноль. В последнем выражении !! превращает 5 в единицу.
  runtime::Input input;
  input.values = {std::int64_t{4}};
  ExpectBoth(R"({
    read(a); a = a + 1; write(a);
    write(0 && missing); write(a !! (1 / 0)); write(0 !! a)
  })", "5\n0\n1\n1\n", input);
}

TEST(CompilerEndToEndTest, RestoresBindingsAndKeepsAssignments) {
  // Lexer, Parser, InterpreterVisitor и CompileVisitor → IR → SM writer →
  // SM loader → VM, 6б. Первая ветка не подходит по литералу. Во второй
  // x равен 1, поэтому b = 1 и c = 7 сохраняются, а внешний x остаётся 9.
  ExpectBoth(R"({
    x = 9; b = 2;
    switch ([1, 3]) {
      case [x, 2] -> b = 3
    | case [x@#int, 3] -> b = x; c = x + 6
    | case _ -> b = 0
    }
    write(b); write(c); write(x)
  })", "1\n7\n9\n");
}

TEST(CompilerEndToEndTest, ReversesListUsingHeadAndTail) {
  // Lexer, Parser, InterpreterVisitor и CompileVisitor → IR → SM writer →
  // SM loader → VM, 6б. Каждая голова переносится в начало результата,
  // поэтому {1, 2, 3} разворачивается, а пустой список остаётся пустым.
  ExpectBoth(R"({
    fun rev(xs) {
      var result = {};
      while (xs != {}) {
        switch (xs) { case h : tl -> result = h : result; xs = tl }
      }
      return result
    }
    write(rev({1, 2, 3})); write(rev({}))
  })", "{3, 2, 1}\n{}\n");
}

TEST(CompilerEndToEndTest, EvaluatesNestedConstructorsInRecursiveFrames) {
  // Lexer, Parser, InterpreterVisitor и CompileVisitor → IR → SM writer →
  // SM loader → VM, 6б. В каждом кадре свои аргумент и привязки списка.
  // Вложенный Mul даёт 24, после возврата Add прибавляет 2 и получает 26.
  ExpectBoth(R"({
    fun eval(expr) {
      switch (expr) {
        case Num(n) -> return n
      | case Add({left, right}) -> return eval(left) + eval(right)
      | case Mul({left, right}) -> return eval(left) * eval(right)
      }
    }
    write(eval(Add({Num(2), Mul({Num(3), Num(8)})})))
  })", "26\n");
}

TEST(CompilerEndToEndTest, ReportsUnmatchedValue) {
  // Lexer, Parser и CompileVisitor → IR → SM writer → SM loader → VM,
  // 6б. Число 7 не строка, поэтому переход ведёт к MF с исходным значением.
  const auto ast = Parse("{ switch (7) { case #string -> skip } }");
  const auto sm = WriteSm(CompileAst(ast, AstTarget::kStackMachine));
  const auto code = LoadSm(sm);
  ASSERT_FALSE(code.instructions.empty());
  ASSERT_TRUE(std::holds_alternative<ir::MatchFailure>(code.instructions.back()));
  ExpectVmError(code.instructions, code.instructions.size() - 1,
                "match failure on 7");
}

}
