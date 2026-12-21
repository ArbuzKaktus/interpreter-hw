#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <cstdint>
#include <limits>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <variant>

#include "cli/input.h"
#include "parser/ast/ast_loader.h"
#include "parser/lexer/Lexer.h"
#include "parser/parser/Parser.h"
#include "parser/source.h"

namespace {

using nlohmann::json;
using namespace nlohmann::literals;

std::unique_ptr<ScopeStmt> Parse(std::string_view code) {
  return Parser(Lexer(code).Tokenize()).Parse();
}

json Source(const std::string& code) {
  std::istringstream input(code);
  return ParseSource(input);
}

TEST(Lexer, NamesAndCommentOffsets) {
  // Lexer пропускает оба вида комментариев, но считает их байты в позициях.
  // Только точное слово write зарезервировано, заглавная буква выделяет конструктор.
  constexpr std::string_view code = "write (* x *) write_2' -- y\nPair 007";
  const auto tokens = Lexer(code).Tokenize();
  ASSERT_EQ(tokens.size(), 5u);
  EXPECT_EQ(tokens[0].type, TokenType::kKeyword);
  EXPECT_EQ(tokens[1].type, TokenType::kIdentifier);
  EXPECT_EQ(tokens[1].lexeme, "write_2'");
  EXPECT_EQ(tokens[1].position, code.find("write_2"));
  EXPECT_EQ(tokens[2].type, TokenType::kUpperIdentifier);
  EXPECT_EQ(tokens[2].position, code.find("Pair"));
  EXPECT_EQ(tokens[3].type, TokenType::kNumber);
  EXPECT_EQ(tokens[3].lexeme, "007");
  EXPECT_EQ(tokens[4].type, TokenType::kEof);
  EXPECT_EQ(tokens[4].position, code.size());
}

TEST(Lexer, OperatorsAndQuotedTokens) {
  // Lexer берёт длинные операторы целиком, отличает стрелку от минуса
  // и сохраняет экранирование и знаки комментария внутри кавычек.
  const auto tokens = Lexer(R"(->-=>=!=&&!! "--\"x" '\n')").Tokenize();
  ASSERT_EQ(tokens.size(), 9u);
  EXPECT_EQ(tokens[0].type, TokenType::kArrow);
  int i = 1;
  for (const auto* op : {"-=", ">=", "!=", "&&", "!!"}) {
    EXPECT_EQ(tokens[i].type, TokenType::kOperator);
    EXPECT_EQ(tokens[i].lexeme, op);
    ++i;
  }
  EXPECT_EQ(tokens[6].type, TokenType::kString);
  EXPECT_EQ(tokens[6].lexeme, R"("--\"x")");
  EXPECT_EQ(tokens[7].type, TokenType::kChar);
  EXPECT_EQ(tokens[7].lexeme, R"('\n')");
}

TEST(Lexer, ReportsStartOfInvalidToken) {
  // Lexer указывает на начало незакрытых комментария и строки, слишком
  // длинного символьного литерала или неизвестного знака сразу после «x ».
  for (const auto* code : {"x (*", "x \"abc\\", "x 'ab'", "x ?"}) {
    SCOPED_TRACE(code);
    try {
      Lexer(code).Tokenize();
      FAIL() << "Ожидалась ошибка Lexer";
    } catch (const LexerError& error) {
      EXPECT_EQ(error.GetPosition(), 2u);
    }
  }
}

TEST(Parser, ArithmeticAndListAssociativity) {
  // Lexer и Parser строят AST для 9 - 3 - 2 * 4 и списка. Умножение
  // сильнее вычитания, вычитания группируются слева, а двоеточия справа.
  const auto scope = Parse("{ write(9 - 3 - 2 * 4 : 5 : {}) }");
  const auto& write = dynamic_cast<const WriteStmt&>(*scope->statements.at(0));
  const auto& list = dynamic_cast<const BinaryExpr&>(*write.expression);
  EXPECT_EQ(list.op, ":");
  EXPECT_EQ(dynamic_cast<const BinaryExpr&>(*list.right).op, ":");
  const auto& diff = dynamic_cast<const BinaryExpr&>(*list.left);
  EXPECT_EQ(diff.op, "-");
  EXPECT_EQ(dynamic_cast<const BinaryExpr&>(*diff.left).op, "-");
  EXPECT_EQ(dynamic_cast<const BinaryExpr&>(*diff.right).op, "*");
}

TEST(Parser, FunctionAndNestedScope) {
  // Lexer и Parser разделяют области AST. Локальная x может скрыть внешнюю,
  // а перед elif и else пустой return не захватывает следующую ветку.
  const auto scope = Parse(R"({
    var x = 1
    fun f(a) { var x = a; if (a) return elif (x) return else return x }
    f(x)
  })");
  ASSERT_EQ(scope->declarations.size(), 2u);
  const auto& fun = std::get<FunctionDecl>(scope->declarations[1]);
  EXPECT_EQ(fun.name, "f");
  ASSERT_EQ(fun.parameters.size(), 1u);
  EXPECT_EQ(fun.parameters.front(), "a");
  EXPECT_EQ(std::get<VarDecl>(fun.body->declarations.at(0)).name, "x");
  const auto& first = dynamic_cast<const IfStmt&>(*fun.body->statements.at(0));
  EXPECT_FALSE(dynamic_cast<const ReturnStmt&>(*first.then_branch).value);
  ASSERT_TRUE(first.else_branch);
  const auto& next = dynamic_cast<const IfStmt&>(*first.else_branch);
  EXPECT_FALSE(dynamic_cast<const ReturnStmt&>(*next.then_branch).value);
  ASSERT_TRUE(next.else_branch);
  EXPECT_TRUE(dynamic_cast<const ReturnStmt&>(*next.else_branch).value);
}

TEST(Parser, EmptyReturnInLoops) {
  // Lexer и Parser разбирают return без точки с запятой перед while и закрывающей
  // скобкой. В AST тело do и шаг for должны быть пустыми return.
  const auto scope = Parse("{ do return while (x) for (skip; x; return) skip }");
  ASSERT_EQ(scope->statements.size(), 2u);
  const auto& doLoop = dynamic_cast<const DoWhileStmt&>(*scope->statements[0]);
  const auto& forLoop = dynamic_cast<const ForStmt&>(*scope->statements[1]);
  EXPECT_FALSE(dynamic_cast<const ReturnStmt&>(*doLoop.body).value);
  EXPECT_FALSE(dynamic_cast<const ReturnStmt&>(*forLoop.increment).value);
}

TEST(Parser, EmptyReturnBeforeReadAndWrite) {
  // Lexer и Parser отделяют write и read от пустых return без точки с запятой.
  // В AST должны остаться четыре инструкции в исходном порядке.
  const auto scope = Parse("{ return write(1) return read(x) }");
  ASSERT_EQ(scope->statements.size(), 4u);
  EXPECT_FALSE(dynamic_cast<const ReturnStmt&>(*scope->statements[0]).value);
  EXPECT_NE(dynamic_cast<const WriteStmt*>(scope->statements[1].get()), nullptr);
  EXPECT_FALSE(dynamic_cast<const ReturnStmt&>(*scope->statements[2]).value);
  EXPECT_EQ(dynamic_cast<const ReadStmt&>(*scope->statements[3]).identifier, "x");
}

TEST(Parser, ReturnKeepsCallAndListExpressions) {
  // Lexer и Parser разбирают вызов и пустой список после return как значения.
  // В AST ни вызов, ни фигурные скобки не образуют отдельную инструкцию.
  const auto scope = Parse("{ return f(); return {} }");
  ASSERT_EQ(scope->statements.size(), 2u);
  const auto& first = dynamic_cast<const ReturnStmt&>(*scope->statements[0]);
  const auto& second = dynamic_cast<const ReturnStmt&>(*scope->statements[1]);
  EXPECT_NE(dynamic_cast<const CallExpr*>(first.value.get()), nullptr);
  EXPECT_NE(dynamic_cast<const MapExpr*>(second.value.get()), nullptr);
}

TEST(Parser, RejectsMalformedSyntax) {
  // Lexer распознаёт токены, но Parser требует один полный блок, имя для read,
  // операнд после плюса, элемент после запятой и стрелку после образца.
  for (const auto* code : {"", "write(1)", "{skip", "{} {}", "{read(1)}",
                           "{write(1 + )}", "{a = [1,]}",
                           "{switch(x) {case _ skip}}"}) {
    SCOPED_TRACE(code);
    EXPECT_THROW(Parse(code), std::runtime_error);
  }
}

TEST(Parser, RejectsDuplicateNames) {
  // Lexer, Parser и ScopeStmt запрещают повтор переменной, совпадение имён
  // функции и переменной в одном блоке и два одинаковых параметра функции.
  for (const auto* code : {"{var x, x}", "{var x fun x() {}}", "{fun f(a,a) {}}"}) {
    SCOPED_TRACE(code);
    EXPECT_THROW(Parse(code), std::runtime_error);
  }
}

TEST(JsonAstLoader, FlattensSequenceWithoutLosingOrder) {
  // LoadProgram разворачивает вложенные seq в BlockStmt и убирает skip.
  // В AST остаются чтение и присваивание той же переменной с оператором +.
  const auto program = LoadProgram(R"({
    "seq":{"left":{"seq":{"left":"skip","right":{"read":"x"}}},
           "right":{"assn":{"dst":{"var":"x"},"op":"+","src":{"const":1}}}}
  })"_json);
  const auto& block = dynamic_cast<const BlockStmt&>(*program);
  ASSERT_EQ(block.statements.size(), 2u);
  EXPECT_EQ(dynamic_cast<const ReadStmt&>(*block.statements[0]).identifier, "x");
  const auto& assign = dynamic_cast<const AssignStmt&>(*block.statements[1]);
  EXPECT_EQ(dynamic_cast<const IdentifierExpr&>(*assign.target).name, "x");
  EXPECT_EQ(assign.op, "+");
  EXPECT_EQ(dynamic_cast<const LiteralExpr&>(*assign.value).value, "1");
}

TEST(JsonAstLoader, DistinguishesTypesFromStringPatterns) {
  // LoadProgram сверяет образцы с типами IR. Четыре известных имени дают
  // TypePattern, неизвестное имя остаётся строкой, а «_» подходит ко всему.
  const auto program = LoadProgram(R"({"switch":{"scrutinee":{"var":"v"},
    "branches":[{"pattern":"#int","branch":"skip"},
                {"pattern":"#string","branch":"skip"},
                {"pattern":"#array","branch":"skip"},
                {"pattern":"#sexp","branch":"skip"},
                {"pattern":"#other","branch":"skip"},
                {"pattern":"_","branch":"skip"}]}})"_json);
  const auto& branches = dynamic_cast<const SwitchStmt&>(*program).branches;
  ASSERT_EQ(branches.size(), 6u);
  int i = 0;
  for (const auto* name : {"int", "string", "array", "sexp"}) {
    EXPECT_EQ(dynamic_cast<const TypePattern&>(*branches[i].pattern).type, name);
    ++i;
  }
  EXPECT_EQ(dynamic_cast<const LiteralPattern&>(*branches[4].pattern).value,
            "\"#other\"");
  EXPECT_NE(dynamic_cast<const WildcardPattern*>(branches[5].pattern.get()), nullptr);
}

TEST(JsonAstLoader, RejectsInvalidExpressions) {
  // В LoadProgram константа должна быть целым int64 без лишних полей.
  // У переменной и S-выражения нужны имена, у массива и вызова — массивы элементов.
  for (const auto& expr : {R"({"const":true})"_json, R"({"const":1.5})"_json,
                           R"({"const":9223372036854775808})"_json,
                           R"({"const":1,"var":"a"})"_json, R"({"var":""})"_json,
                           R"({"sexp":"","args":[]})"_json, R"({"array":1})"_json,
                           R"({"call":{"fun":"f","args":null}})"_json}) {
    SCOPED_TRACE(expr.dump());
    EXPECT_THROW(LoadProgram({{"write", expr}}), std::runtime_error);
  }
}

TEST(JsonAstLoader, RejectsMalformedStatements) {
  // LoadProgram требует известную инструкцию, строку для read, обе части
  // seq, хотя бы одну ветку switch и настоящее имя для привязки образца.
  for (const auto& stmt : {
           R"({"unknown":1})"_json, R"({"read":0})"_json,
           R"({"seq":{"left":"skip"}})"_json,
           R"({"switch":{"scrutinee":{"const":0},"branches":[]}})"_json,
           R"({"switch":{"scrutinee":{"const":0},"branches":[
                {"pattern":{"bind":{"name":"_","pattern":"_"}},"branch":"skip"}]}})"_json}) {
    SCOPED_TRACE(stmt.dump());
    EXPECT_THROW(LoadProgram(stmt), std::runtime_error);
  }
}

TEST(JsonAstLoader, RejectsInvalidFunctionParameters) {
  // LoadProgram требует непустые имена параметров, а ScopeStmt запрещает
  // их повтор. Ни пустое имя, ни число, ни два x не образуют допустимую функцию.
  auto program = R"({"scope":{"decls":[{"name":"f","spec":{
    "fun":{"args":[],"body":"skip"}}}],"body":"skip"}})"_json;
  for (const auto& args : {R"([""])"_json, "[1]"_json, R"(["x","x"])"_json}) {
    SCOPED_TRACE(args.dump());
    program["scope"]["decls"][0]["spec"]["fun"]["args"] = args;
    EXPECT_THROW(LoadProgram(program), std::runtime_error);
  }
}

TEST(JsonVisitor, EmptyBlockAndOmittedElse) {
  // ParseSource, Lexer, Parser и JsonVisitor заменяют пустой блок и пропущенную
  // ветку else на skip, сохраняя проверку условия после тела цикла do.
  EXPECT_EQ(Source("{do if (x) {} while (y)}"), R"({"do":{
    "body":{"if":{"cond":{"var":"x"},"then":"skip","else":"skip"}},
    "cond":{"var":"y"}
  }})"_json);
}

TEST(JsonVisitor, IncrementKeepsReadTarget) {
  // ParseSource через Lexer, Parser и JsonVisitor сохраняет порядок примера
  // 03-increment. Чтение, сложение, запись и вывод используют одно имя a.
  EXPECT_EQ(Source("{ read(a); a = a + 1; write(a); }"), R"({
    "seq":{"left":{"read":"a"},"right":{"seq":{
      "left":{"assn":{"dst":"a","src":{"binop":"+","left":{"var":"a"},"right":{"const":1}}}},
      "right":{"write":{"var":"a"}}}}}
  })"_json);
}

TEST(JsonVisitor, LiteralTypesAndLimits) {
  // ParseSource, Lexer, Parser и JsonVisitor сохраняют крайние int64 и строку,
  // а символы заменяют их кодами. LoadProgram и EmitJson сохраняют этот массив.
  const auto ast = Source(R"({write([-9223372036854775808, 9223372036854775807,
                                     "42", 'A', '\n', '\0', []])})");
  EXPECT_EQ(ast, R"({"write":{"array":[{"const":-9223372036854775808},
    {"const":9223372036854775807},{"string":"42"},{"const":65},
    {"const":10},{"const":0},{"array":[]}]}})"_json);
  EXPECT_EQ(EmitJson(LoadProgram(ast)), ast);
}

TEST(JsonVisitor, ForLoopAndIndexedUpdate) {
  // ParseSource, Lexer, Parser и JsonVisitor разворачивают for в инициализацию
  // и while. Составная запись в элемент сначала читает его, шаг идёт после неё.
  const auto ast = Source("{for (i = 0; i < a.length; i += 1) a[i] *= 2}");
  EXPECT_EQ(ast, R"({"seq":{
    "left":{"assn":{"dst":"i","src":{"const":0}}},
    "right":{"while":{
      "cond":{"binop":"<","left":{"var":"i"},"right":{"length":{"var":"a"}}},
      "body":{"seq":{
        "left":{"set":{"dst":{"var":"a"},"idx":{"var":"i"},"value":{
          "binop":"*","left":{"elem":{"var":"a"},"index":{"var":"i"}},"right":{"const":2}}}},
        "right":{"assn":{"dst":"i","op":"+","src":{"const":1}}}
      }}
    }}
  }})"_json);
}

TEST(JsonVisitor, ListPatternsAndBindings) {
  // ParseSource, Lexer, Parser и JsonVisitor кодируют список и образец h:t
  // через cons, пустой список через nil, а имена через bind. Загрузчик AST
  // и EmitJson должны сохранить порядок веток, тип и вложенный конструктор.
  const auto ast = Source(R"({
    switch ({Num(2)}) {
      case {} -> skip
    | case Num(n@#int) : tail -> write(n)
    }
  })");
  EXPECT_EQ(ast, R"({"switch":{
    "scrutinee":{"sexp":"cons","args":[{"sexp":"Num","args":[{"const":2}]},
                                      {"sexp":"nil","args":[]}]},
    "branches":[
      {"pattern":{"sexp":"nil","args":[]},"branch":"skip"},
      {"pattern":{"sexp":"cons","args":[
        {"sexp":"Num","args":[{"bind":{"name":"n","pattern":"#int"}}]},
        {"bind":{"name":"tail","pattern":{"wildcard":[]}}}]},
       "branch":{"write":{"var":"n"}}}
    ]
  }})"_json);
  EXPECT_EQ(EmitJson(LoadProgram(ast)), ast);
}

TEST(JsonVisitor, ScopeInitializersAndCalls) {
  // ParseSource, Lexer, Parser и JsonVisitor выносят инициализацию в начало
  // тела scope в порядке объявлений. LoadProgram и EmitJson сохраняют обе
  // формы вызова и пустой return, который кодируется пустой строкой.
  const auto ast = Source(R"({
    var x = 1, y = x
    fun f(a) { if (a) return a else return }
    f(x); write(f(y))
  })");
  const auto& scope = ast.at("scope");
  EXPECT_EQ(scope.at("decls").at(2), R"({"name":"f","spec":{"fun":{
    "args":["a"],"body":{"if":{"cond":{"var":"a"},
    "then":{"return":{"expr":{"var":"a"}}},"else":{"return":""}}}}}})"_json);
  const auto& body = scope.at("body").at("seq");
  EXPECT_EQ(body.at("left"), R"({"assn":{"dst":"x","src":{"const":1}}})"_json);
  EXPECT_EQ(body.at("right").at("seq").at("left"),
            R"({"assn":{"dst":"y","src":{"var":"x"}}})"_json);
  EXPECT_EQ(EmitJson(LoadProgram(ast)), ast);
}

TEST(JsonVisitor, RejectsInvalidStatementsAndLiterals) {
  // После Lexer и Parser в ParseSource JsonVisitor отклоняет запись в число,
  // выражение без вызова, неизвестную escape-последовательность и выход за int64.
  EXPECT_THROW(Source("{1 = 2}"), std::runtime_error);
  EXPECT_THROW(Source("{x + 1}"), std::runtime_error);
  EXPECT_THROW(Source(R"({write('\q')})"), std::runtime_error);
  EXPECT_THROW(Source("{write(9223372036854775808)}"), std::out_of_range);
}

TEST(ParseInput, EmptyAndSigned64BitValues) {
  // ParseInput без ввода даёт пустую очередь. В режиме AST runtime::Integer
  // извлекает +0 и обе границы int64, а переполнение отклоняется при разборе.
  EXPECT_TRUE(ParseInput("", false).values.empty());
  const auto input =
      ParseInput(" -9223372036854775808, +0, 9223372036854775807 ", false);
  ASSERT_EQ(input.values.size(), 3u);
  EXPECT_EQ(runtime::Integer(input.values[0]),
            std::numeric_limits<std::int64_t>::min());
  EXPECT_EQ(runtime::Integer(input.values[1]), 0);
  EXPECT_EQ(runtime::Integer(input.values[2]),
            std::numeric_limits<std::int64_t>::max());
  EXPECT_THROW(ParseInput("-9223372036854775809", false), std::runtime_error);
  EXPECT_THROW(ParseInput("9223372036854775808", false), std::runtime_error);
}

TEST(ParseInput, SmChecksNumbersAtEveryDepth) {
  // В режиме SM ParseInput и runtime::Integer сохраняют границы int32. Ведущий
  // плюс запрещён, диапазон проверяется и в массиве, и в S-выражении.
  const auto input = ParseInput("-2147483648,2147483647", true);
  ASSERT_EQ(input.values.size(), 2u);
  EXPECT_EQ(runtime::Integer(input.values[0]),
            std::numeric_limits<std::int32_t>::min());
  EXPECT_EQ(runtime::Integer(input.values[1]),
            std::numeric_limits<std::int32_t>::max());
  EXPECT_THROW(ParseInput("+1", true), std::runtime_error);
  EXPECT_THROW(ParseInput("[-2147483649]", true), std::runtime_error);
  EXPECT_THROW(ParseInput("Num(2147483648)", true), std::runtime_error);
}

TEST(ParseInput, NestedValuesAndSeparators) {
  // ParseInput и runtime::Heap сохраняют два значения для read. В массиве
  // текст без кавычек становится строкой, внутри кавычек разделители остаются
  // текстом, а во втором значении список сохраняет порядок конструкторов.
  const auto input =
      ParseInput(R"([plain text  ; [3,"a,b;c"]], {Leaf; Pair(2, {})})", false);
  ASSERT_EQ(input.values.size(), 2u);
  std::ostringstream first, second;
  input.heap.Write(input.values[0], first);
  input.heap.Write(input.values[1], second);
  EXPECT_EQ(first.str(), R"(["plain text", [3, "a,b;c"]])");
  EXPECT_EQ(second.str(), "{Leaf, Pair (2, {})}");
}

TEST(ParseInput, RejectsMalformedValues) {
  // ParseInput отклоняет пустые позиции, лишний текст, неверное экранирование,
  // незакрытые скобки и точку с запятой вне массива или списка.
  for (const auto* text : {",1", "1,", "1,,2", "1x", R"("\q")", "[1", "{1]",
                           "Pair(1", "1;2", "Pair(1;2)"}) {
    SCOPED_TRACE(text);
    EXPECT_THROW(ParseInput(text, false), std::runtime_error);
  }
}

TEST(ParseInput, NestingLimit) {
  // ParseInput допускает 256 вложенных массивов в runtime::Heap, а следующий
  // уровень превышает предел глубины даже при единственном числе внутри.
  const auto nested = std::string(256, '[') + "0" + std::string(256, ']');
  EXPECT_NO_THROW(ParseInput(nested, false));
  EXPECT_THROW(ParseInput("[" + nested + "]", false), std::runtime_error);
}

}
