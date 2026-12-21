#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <cstdint>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

#include "interpreter/interpreter_visitor.h"
#include "parser/ast/ast_loader.h"
#include "parser/lexer/Lexer.h"
#include "parser/parser/Parser.h"
#include "vm/arithmetic.h"

namespace {

using ir::BinaryOp;
using runtime::Apply;
using runtime::Array;
using runtime::BinaryResult;
using runtime::Integer;
using runtime::Sexp;

std::string Render(const runtime::Heap& heap, const runtime::Value& value) {
  std::ostringstream output;
  heap.Write(value, output);
  return output.str();
}

TEST(Heap, ArrayConcatenationSharesOnlyNestedObjects) {
  // Heap копирует ячейки при сложении массивов. Замена крайних чисел видна
  // только в сумме, а запись во вложенный массив видна и в левом операнде.
  runtime::Heap heap;
  const auto inner = heap.Allocate(Array{2});
  const auto left = heap.Allocate(Array{1, inner});
  const auto right = heap.Allocate(Array{3});
  const auto sum = heap.TryConcat(left, right);
  ASSERT_TRUE(sum);
  EXPECT_EQ(heap.Length(*sum), 3);
  heap.Set(*sum, 0, 9);
  heap.Set(heap.Elem(*sum, 1), 0, 4);
  heap.Set(*sum, 2, 8);
  EXPECT_EQ(Render(heap, left), "[1, [4]]");
  EXPECT_EQ(Render(heap, right), "[3]");
  EXPECT_EQ(Render(heap, *sum), "[9, [4], 8]");
}

TEST(Heap, IndexBoundsAndTypes) {
  // Heap принимает индексы от нуля до длины без правой границы.
  // В пустом массиве нет ячеек, число и ссылка не взаимозаменяемы.
  runtime::Heap heap;
  const auto empty = heap.Allocate(Array{});
  const auto one = heap.Allocate(Array{7});
  EXPECT_THROW(heap.Elem(empty, 0), std::runtime_error);
  EXPECT_THROW(heap.Elem(one, -1), std::runtime_error);
  EXPECT_THROW(heap.Set(one, 1, 8), std::runtime_error);
  EXPECT_EQ(Integer(heap.Elem(one, 0)), 7);
  EXPECT_THROW(heap.Elem(7, 0), std::runtime_error);
  EXPECT_THROW(Integer(one), std::runtime_error);
}

TEST(Heap, StringBytes) {
  // Heap хранит строку как байты. Ноль не обрывает строку, 255 читается
  // без знака, а числа за пределами байта и ссылки записать нельзя.
  runtime::Heap heap;
  const auto s = heap.Allocate(std::string("ab"));
  heap.Set(s, 0, 0);
  heap.Set(s, 1, 255);
  EXPECT_EQ(heap.Length(s), 2);
  EXPECT_EQ(Integer(heap.Elem(s, 0)), 0);
  EXPECT_EQ(Integer(heap.Elem(s, 1)), 255);
  EXPECT_THROW(heap.Set(s, 0, -1), std::runtime_error);
  EXPECT_THROW(heap.Set(s, 0, 256), std::runtime_error);
  EXPECT_THROW(heap.Set(s, 0, s), std::runtime_error);
  EXPECT_THROW(heap.Elem(s, 2), std::runtime_error);
}

TEST(Heap, StringConcatenationAndQuoting) {
  // Heap приписывает десятичные числа с нужной стороны, а при выводе
  // экранирует кавычку и обратную косую черту внутри полученной строки.
  runtime::Heap heap;
  const auto quote = heap.Allocate(std::string("\""));
  const auto slash = heap.Allocate(std::string("\\"));
  const auto left = heap.TryConcat(-2, quote);
  const auto right = heap.TryConcat(slash, 30);
  ASSERT_TRUE(left);
  ASSERT_TRUE(right);
  const auto both = heap.TryConcat(*left, *right);
  ASSERT_TRUE(both);
  EXPECT_EQ(Render(heap, *both), R"("-2\"\\30")");
}

TEST(Heap, SexpFieldsAndTag) {
  // Heap и IR проверяют имя и арность конструктора. Замена поля Pair
  // меняет его содержимое, сохраняя тег и число полей.
  using Kind = ir::PatternKind;
  runtime::Heap heap;
  const auto pair = heap.Allocate(Sexp{"Pair", {1, 2}});
  heap.Set(pair, 1, heap.Allocate(Sexp{"End", {}}));
  EXPECT_EQ(heap.Length(pair), 2);
  EXPECT_EQ(Render(heap, heap.Elem(pair, 1)), "End");
  EXPECT_EQ(Render(heap, pair), "Pair (1, End)");
  EXPECT_TRUE(heap.Matches(pair, {Kind::kSexp, {}}));
  EXPECT_TRUE(heap.Matches(pair, {Kind::kTag, "Pair", 2}));
  EXPECT_FALSE(heap.Matches(pair, {Kind::kTag, "Pair", 1}));
  EXPECT_FALSE(heap.Matches(pair, {Kind::kTag, "Other", 2}));
  EXPECT_THROW(heap.Set(pair, 2, 0), std::runtime_error);
}

TEST(Heap, SharedAndInvalidListTails) {
  // Heap дважды печатает общий хвост, завершающийся nil. Число вместо
  // хвоста и ссылка cons на себя не образуют конечного списка.
  runtime::Heap heap;
  const auto nil = heap.Allocate(Sexp{"nil", {}});
  const auto tail = heap.Allocate(Sexp{"cons", {2, nil}});
  const auto list = heap.Allocate(Sexp{"cons", {1, tail}});
  EXPECT_EQ(Render(heap, heap.Allocate(Array{list, tail})), "[{1, 2}, {2}]");
  heap.Set(tail, 1, 0);
  EXPECT_THROW(Render(heap, list), std::runtime_error);
  heap.Set(tail, 1, tail);
  EXPECT_THROW(Render(heap, list), std::runtime_error);
}

TEST(Heap, StructuralOrder) {
  // Heap сравнивает строки и массивы до первого различия, затем по длине.
  // У Sexp сначала важен тег, при одинаковом теге арность важнее полей.
  runtime::Heap heap;
  const auto a = heap.Allocate(Array{1});
  const auto b = heap.Allocate(Array{1, 0});
  const auto c = heap.Allocate(Array{9});
  EXPECT_LT(heap.Compare(a, b).value(), 0);
  EXPECT_GT(heap.Compare(c, b).value(), 0);
  EXPECT_GT(heap.Compare(heap.Allocate(std::string("z")),
                         heap.Allocate(std::string("aa"))).value(), 0);
  const auto small = heap.Allocate(Sexp{"A", {9}});
  const auto large = heap.Allocate(Sexp{"A", {0, 0}});
  const auto last = heap.Allocate(Sexp{"Z", {}});
  EXPECT_LT(heap.Compare(small, large).value(), 0);
  EXPECT_LT(heap.Compare(large, last).value(), 0);
  EXPECT_FALSE(heap.Compare(a, small));
}

TEST(Heap, RecursiveStructures) {
  // Heap сравнивает два цикла из массива и Sexp. После повторной пары
  // ссылок решает второе поле, а вывести бесконечную структуру нельзя.
  runtime::Heap heap;
  const auto a = heap.Allocate(Array{0});
  const auto b = heap.Allocate(Array{0});
  const auto x = heap.Allocate(Sexp{"Node", {a, 1}});
  const auto y = heap.Allocate(Sexp{"Node", {b, 1}});
  heap.Set(a, 0, x);
  heap.Set(b, 0, y);
  EXPECT_EQ(heap.Compare(a, b), 0);
  heap.Set(y, 1, 2);
  EXPECT_LT(heap.Compare(a, b).value(), 0);
  EXPECT_GT(heap.Compare(b, a).value(), 0);
  EXPECT_THROW(Render(heap, a), std::runtime_error);
}

TEST(Arithmetic, CheckedOverflow) {
  // Арифметика IR в режиме int64 принимает граничные результаты.
  // Переполнение даёт ошибку, но остаток от деления минимума на −1 равен 0.
  using Limits = std::numeric_limits<std::int64_t>;
  constexpr auto mode = IntegerMode::kChecked64;
  EXPECT_EQ(Apply(BinaryOp::kAdd, Limits::max() - 1, 1, mode), Limits::max());
  EXPECT_THROW(Apply(BinaryOp::kAdd, Limits::max(), 1, mode),
               std::runtime_error);
  EXPECT_THROW(Apply(BinaryOp::kSub, Limits::min(), 1, mode),
               std::runtime_error);
  EXPECT_THROW(Apply(BinaryOp::kMul, Limits::max(), 2, mode),
               std::runtime_error);
  EXPECT_THROW(Apply(BinaryOp::kDiv, Limits::min(), -1, mode),
               std::runtime_error);
  EXPECT_EQ(Apply(BinaryOp::kRem, Limits::min(), -1, mode), 0);
}

TEST(Arithmetic, Wrapping32) {
  // Арифметика IR в режиме int32 оставляет младшие 32 бита. Границы
  // переходят друг в друга, а произведение 65536 на 65536 даёт ноль.
  using Limits = std::numeric_limits<std::int32_t>;
  constexpr auto mode = IntegerMode::kWrapping32;
  EXPECT_EQ(Apply(BinaryOp::kAdd, Limits::max(), 1, mode), Limits::min());
  EXPECT_EQ(Apply(BinaryOp::kSub, Limits::min(), 1, mode), Limits::max());
  EXPECT_EQ(Apply(BinaryOp::kMul, 65536, 65536, mode), 0);
  EXPECT_EQ(Apply(BinaryOp::kDiv, Limits::min(), -1, mode), Limits::min());
}

TEST(Arithmetic, SignedDivisionAndRemainder) {
  // Арифметика IR усекает частное к нулю, остаток сохраняет знак делимого.
  // При нулевом делителе обе операции должны завершиться ошибкой.
  constexpr auto mode = IntegerMode::kChecked64;
  EXPECT_EQ(Apply(BinaryOp::kDiv, -7, 3, mode), -2);
  EXPECT_EQ(Apply(BinaryOp::kRem, -7, 3, mode), -1);
  EXPECT_EQ(Apply(BinaryOp::kRem, 7, -3, mode), 1);
  EXPECT_THROW(Apply(BinaryOp::kDiv, 1, 0, mode), std::runtime_error);
  EXPECT_THROW(Apply(BinaryOp::kRem, 1, 0, mode), std::runtime_error);
}

TEST(Arithmetic, BooleanResults) {
  // Арифметика IR сводит сравнения и логические операции к 0 или 1.
  // Для равных чисел < и > ложны, а в логике любое ненулевое число истинно.
  constexpr auto mode = IntegerMode::kChecked64;
  EXPECT_EQ(Apply(BinaryOp::kEq, 3, 3, mode), 1);
  EXPECT_EQ(Apply(BinaryOp::kNe, 3, 3, mode), 0);
  EXPECT_EQ(Apply(BinaryOp::kLt, 3, 3, mode), 0);
  EXPECT_EQ(Apply(BinaryOp::kLe, 3, 3, mode), 1);
  EXPECT_EQ(Apply(BinaryOp::kGt, 3, 3, mode), 0);
  EXPECT_EQ(Apply(BinaryOp::kGe, 3, 3, mode), 1);
  EXPECT_EQ(Apply(BinaryOp::kAnd, -2, 3, mode), 1);
  EXPECT_EQ(Apply(BinaryOp::kAnd, -2, 0, mode), 0);
  EXPECT_EQ(Apply(BinaryOp::kOr, 0, -2, mode), 1);
  EXPECT_EQ(Apply(BinaryOp::kOr, 0, 0, mode), 0);
}

TEST(Arithmetic, IncompatibleOperands) {
  // BinaryResult, IR и Heap обнаруживают несовместимые элементы массивов.
  // Равенство ложно, порядок не определён, вычитать массивы нельзя.
  constexpr auto mode = IntegerMode::kChecked64;
  runtime::Heap heap;
  const auto a = heap.Allocate(Array{1});
  const auto b = heap.Allocate(Array{heap.Allocate(std::string("1"))});
  EXPECT_EQ(Integer(BinaryResult(BinaryOp::kEq, a, b, heap, mode)), 0);
  EXPECT_THROW(BinaryResult(BinaryOp::kLt, a, b, heap, mode),
               std::runtime_error);
  EXPECT_THROW(BinaryResult(BinaryOp::kSub, a, b, heap, mode),
               std::runtime_error);
}

StmtPtr Parse(std::string_view code) {
  return Parser(Lexer(code).Tokenize()).Parse();
}

std::string Interpret(std::string_view code, runtime::Input input = {},
                      IntegerMode mode = IntegerMode::kChecked64,
                      bool dynamic_scope = false) {
  std::ostringstream output;
  ExecuteAst(Parse(code), input, output, mode, dynamic_scope);
  return output.str();
}

void ExpectFailure(std::string_view code, std::string_view message,
                   std::string_view expected_output = {}) {
  SCOPED_TRACE(std::string(code));
  const auto program = Parse(code);
  runtime::Input input;
  std::ostringstream output;
  try {
    ExecuteAst(program, input, output);
    FAIL() << message;
  } catch (const std::runtime_error& error) {
    EXPECT_EQ(message, error.what());
    EXPECT_EQ(expected_output, output.str());
  }
}

TEST(InterpreterVisitor, JsonReadSetWrite) {
  // Загрузчик JSON, AST, InterpreterVisitor и Heap исполняют read, set и write.
  // Ввод передаёт ссылку, поэтому замена второй ячейки видна и после вызова.
  const auto program = LoadProgram(nlohmann::json::parse(R"({
    "seq": {
      "left": {"read": "a"},
      "right": {"seq": {
        "left": {"set": {"dst": {"var": "a"}, "idx": {"const": 1},
                         "value": {"const": 7}}},
        "right": {"write": {"var": "a"}}
      }}
    }
  })"));
  runtime::Input input;
  const auto array = input.heap.Allocate(Array{1, 2});
  input.values.push_back(array);
  std::ostringstream output;
  ExecuteAst(program, input, output);
  EXPECT_EQ(output.str(), "[1, 7]\n");
  EXPECT_EQ(Integer(input.heap.Elem(array, 1)), 7);
}

TEST(InterpreterVisitor, ReadIncrementAndAssign) {
  // Лексер, парсер, AST, InterpreterVisitor, арифметика IR и Heap исполняют
  // примеры 03 и 04. Присваивание даёт x = 1, а прибавление x к 4 даёт 5.
  EXPECT_EQ(Interpret("{ x = 1; write(x); read(a); a = a + x; write(a) }",
                      {{}, {4}}), "1\n5\n");
}

TEST(InterpreterVisitor, LoopsAndBranches) {
  // Лексер, парсер, AST, InterpreterVisitor, арифметика IR и Heap суммируют
  // 1 и 3 в for. Тело do выполняется один раз, затем while уменьшает 5 до 3.
  EXPECT_EQ(Interpret(R"({
    for (i = 1; i <= 3; i += 1) {
      if (i == 2) skip
      elif (i == 1) sum += 1
      else sum += i
    }
    do sum += 1 while (0)
    while (sum > 3) { write(sum); sum -= 1 }
    write(sum)
  })"), "5\n4\n3\n");
}

TEST(InterpreterVisitor, ShortCircuit) {
  // Лексер, парсер, AST, InterpreterVisitor, IR и Heap проверяют && и !!.
  // Первые две операции пропускают ошибки, следующие вызывают tick по разу.
  EXPECT_EQ(Interpret(R"({
    var calls;
    fun tick() { calls += 1; return 7 }
    write([0 && missing, -1 !! (1 / 0), 2 && tick(), 0 !! tick(), calls])
  })"), "[0, 1, 1, 1, 2]\n");
}

TEST(InterpreterVisitor, IntegerModes) {
  // Лексер, парсер, AST, InterpreterVisitor, арифметика IR и Heap прибавляют
  // единицу к максимуму int32. В int64 число растёт, в int32 даёт минимум.
  constexpr auto code = "{ x = 2147483647; x += 1; write(x) }";
  EXPECT_EQ(Interpret(code), "2147483648\n");
  EXPECT_EQ(Interpret(code, {}, IntegerMode::kWrapping32), "-2147483648\n");
}

TEST(InterpreterVisitor, MutableStringsArraysAndSexp) {
  // Лексер, парсер, AST, InterpreterVisitor, арифметика IR и Heap меняют
  // строку через ссылку в Box. Длина строки ab равна 2, поэтому 3 растёт до 5.
  EXPECT_EQ(Interpret(R"({
    s = "ax"; box = Box([s, 3]);
    box[0][0][1] = 'b'; box[0][1] += s.length;
    write(box); write(s + box[0][1]); write(box.length)
  })"), "Box ([\"ab\", 5])\n\"ab5\"\n1\n");
}

TEST(InterpreterVisitor, CyclicComparison) {
  // Лексер, парсер, AST, InterpreterVisitor, IR и Heap сравнивают циклические
  // массивы по содержимому. Они равны до замены второй единицы на двойку.
  EXPECT_EQ(Interpret(R"({
    a = [0, 1]; b = [0, 1]; a[0] = a; b[0] = b;
    write(a == b); b[1] = 2; write(a < b); write(a != b)
  })"), "1\n1\n1\n");
}

TEST(InterpreterVisitor, ReverseList) {
  // Лексер, парсер, AST, InterpreterVisitor, IR и Heap разбирают список
  // по образцу h:t. Головы идут в начало результата, пустой список не меняется.
  EXPECT_EQ(Interpret(R"({
    fun reverse(xs) {
      var rev = {};
      while (xs != {}) {
        switch (xs) { case h:t -> rev = h:rev; xs = t }
      }
      return rev
    }
    write(reverse({1, 2, 3})); write(reverse({}))
  })"), "{3, 2, 1}\n{}\n");
}

TEST(InterpreterVisitor, TypedBindingsAndFirstMatch) {
  // Лексер, парсер, AST, InterpreterVisitor, IR и Heap сопоставляют массив
  // с четырьмя типами. Строка получает цифру 2, поля массива и узла дают 7.
  // Подходящая ветка завершает поиск до универсального образца.
  EXPECT_EQ(Interpret(R"({
    switch ([2, "a", [3], Box(4)]) {
      case [n@#int, s@#string, a@#array, b@#sexp] ->
        write(s + n); write(a[0] + b[0])
    | case _ -> write(0)
    }
  })"), "\"a2\"\n7\n");
}

TEST(InterpreterVisitor, FailedPatternDiscardsBindings) {
  // Лексер, парсер, AST, InterpreterVisitor, IR и Heap отвергают массив
  // другой длины, неверный тип и литерал. Ветка по умолчанию видит x = 9.
  EXPECT_EQ(Interpret(R"({
    x = 9;
    switch ([1, "b"]) {
      case [x] -> write(0)
    | case [x, #array] -> write(0)
    | case [x, "a"] -> write(0)
    | case _ -> write(x)
    }
  })"), "9\n");
}

TEST(InterpreterVisitor, NestedBranchScopes) {
  // Лексер, парсер, AST, InterpreterVisitor, IR и Heap проверяют видимость
  // в case. Внутри x равен 1 и вместе с y даёт 7. Снаружи сохраняются
  // прежний x, изменение b и новая глобальная c из примеров 11 и 12.
  EXPECT_EQ(Interpret(R"({
    x = 9; b = 2;
    switch (1) {
      case 2 -> b = 3
    | case x ->
        b = x;
        switch (6) { case y -> c = x + y }
    }
    write([x, b, c])
  })"), "[9, 1, 7]\n");
  ExpectFailure("{ switch (1) { case x -> skip } write(x) }",
                "uninitialized variable: x");
}

TEST(InterpreterVisitor, MatchFailureReportsValue) {
  // Лексер, парсер, AST, InterpreterVisitor, IR и Heap отличают строку
  // от массива и пустой список от непустого. Ошибка содержит само значение.
  ExpectFailure(R"({ switch ("a") { case [x] -> write(x) } })",
                "match failure on \"a\"");
  ExpectFailure("{ switch ({1}) { case {} -> skip } }", "match failure on {1}");
}

TEST(InterpreterVisitor, RecursiveExpressionEvaluator) {
  // Лексер, парсер, AST, InterpreterVisitor, арифметика IR и Heap исполняют
  // упражнение с Num, Add и Mul. Вызов Mul даёт 24, Add прибавляет 2.
  EXPECT_EQ(Interpret(R"({
    fun eval(expr) {
      switch (expr) {
        case Num(n) -> return n
      | case Add({left, right}) -> return eval(left) + eval(right)
      | case Mul({left, right}) -> return eval(left) * eval(right)
      }
    }
    write(eval(Add({Num(2), Mul({Num(3), Num(8)})})))
  })"), "26\n");
}

TEST(InterpreterVisitor, LocalInitializationAndArgumentOrder) {
  // Лексер, парсер, AST, InterpreterVisitor, арифметика IR и Heap сначала
  // обнуляют y, поэтому x получает 1, а y затем 2. Вызовы next слева направо
  // дают 1 и 2, параметры функции не меняют внешние x и y.
  EXPECT_EQ(Interpret(R"({
    var x = y + 1, y = x + 1, n;
    fun next() { n += 1; return n }
    fun digits(x, y) { x *= 10; return x + y }
    write(digits(next(), next())); write([x, y, n])
  })"), "12\n[1, 2, 2]\n");
}

TEST(InterpreterVisitor, ReturnUnwindsLoopsAndSwitch) {
  // Лексер, парсер, AST, InterpreterVisitor, IR и Heap возвращают 7 из case
  // до шага for и проверки do. Пустой return и конец функции дают ноль.
  constexpr auto code = R"({
    fun find() {
      do {
        for (i = 0; i < 1; i += 1) {
          switch (7) { case v -> return v }
        }
      } while (missing)
    }
    fun stop() { return; write(99) }
    fun empty() { skip }
    write(find()); write(i); write(stop()); write(empty())
  })";
  EXPECT_EQ(Interpret(code), "7\n0\n0\n0\n");
  EXPECT_EQ(Interpret(code, {}, IntegerMode::kChecked64, true), "7\n0\n0\n0\n");
}

TEST(InterpreterVisitor, CallerBindingsArePrivate) {
  // Лексер, парсер, AST, InterpreterVisitor, IR и Heap вызывают вложенную
  // функцию из case. Она видит глобальные x, y, z, а у вызывающей функции
  // остаются собственные параметр, локальная переменная и имя образца.
  EXPECT_EQ(Interpret(R"({
    var x = 1, y = 2, z = 3;
    fun outer(x) {
      var y = 20;
      fun update() { x += 1; y += 1; z += 1 }
      switch (30) { case z -> update(); write([x, y, z]) }
    }
    outer(10); write([x, y, z])
  })"), "[10, 20, 30]\n[2, 3, 4]\n");
}

TEST(InterpreterVisitor, DynamicScopeAndReturn) {
  // Лексер, парсер, AST, InterpreterVisitor и Heap в обычном режиме читают
  // глобальную x = 1, в динамическом — параметр x = 7. В обоих режимах
  // первый return завершает probe до вызова write.
  constexpr auto code = R"({
    var x = 1;
    fun probe() { return x; write(x); return }
    fun outer(x) { return probe() }
    write(outer(7))
  })";
  EXPECT_EQ(Interpret(code), "1\n");
  EXPECT_EQ(Interpret(code, {}, IntegerMode::kChecked64, true), "7\n");
}

TEST(InterpreterVisitor, EmptyReturnOnlyExitsCurrentCall) {
  // Лексер, парсер, AST, InterpreterVisitor и Heap исполняют вложенный вызов.
  // Пустой return внутри while сразу завершает stop с нулём, а outer
  // продолжает работу и возвращает 1 в обоих режимах видимости.
  constexpr auto code = R"({
    fun stop(n) {
      while (n) { n -= 1; return; write(99) }
      return 9
    }
    fun outer() { var x = stop(1); return x + 1 }
    write(outer())
  })";
  EXPECT_EQ(Interpret(code), "1\n");
  EXPECT_EQ(Interpret(code, {}, IntegerMode::kChecked64, true), "1\n");
}

TEST(InterpreterVisitor, InvalidCallsSkipArguments) {
  // Лексер, парсер, AST и InterpreterVisitor проверяют имя, тип и арность
  // до вычисления аргументов. Во всех трёх случаях Heap не должен вывести 99.
  ExpectFailure("{ fun side() { write(99) } missing(side()) }",
                "undefined function: missing");
  ExpectFailure("{ var x; fun side() { write(99) } x(side()) }",
                "not a function: x");
  ExpectFailure("{ fun side() { write(99) } side(side()) }",
                "wrong number of arguments for side");
}

TEST(InterpreterVisitor, RuntimeErrorsPreserveOutput) {
  // Лексер, парсер, AST, InterpreterVisitor, арифметика IR и Heap сохраняют
  // вывод при нехватке ввода и делении на ноль. Вне функции return запрещён.
  ExpectFailure("{ write(1); read(x) }",
                "not enough input values for read(x)", "1\n");
  ExpectFailure("{ write(2); write(1 / 0) }", "division by zero", "2\n");
  ExpectFailure("{ return 1 }", "return outside function");
}

}
