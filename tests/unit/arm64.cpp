#include "compiler/arm64.h"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <string_view>

namespace {

using namespace nlohmann::literals;

void ExpectArm64Error(const nlohmann::json& sm, std::string_view expected) {
  try {
    EmitArm64(sm);
    FAIL() << sm;
  } catch (const std::runtime_error& error) {
    EXPECT_EQ(expected, error.what());
  }
}

TEST(EmitArm64, BranchToEnd) {
  // LoadSm убирает LABEL из IR, поэтому для JZ после CONST цель равна 2.
  // EmitArm64 должен поставить L2 перед возвратом нуля, так как ST и WRITE нет.
  const auto code = EmitArm64(R"([{"CONST":0},{"JZ":"end"},{"LABEL":"end"}])"_json);
  EXPECT_TRUE(code.contains("  b.eq L2\nL2:\n  mov w0, #0\n"));
}

TEST(EmitArm64, FrameLimit) {
  // В EmitArm64 локальные переменные и стек SM делят 4080 байт.
  // 1019 слов и один CONST занимают ровно 4080 байт, а для DUP места уже нет.
  auto sm = R"([{"OPEN_FRAME":{"locals":1019,"parameters":0}},{"CONST":1}])"_json;
  EXPECT_TRUE(EmitArm64(sm).contains("  sub sp, sp, #4080\n"));
  sm.push_back("DUP");
  ExpectArm64Error(sm, "SM instruction 2: ARM64 stack frame exceeds 4080 bytes");
}

TEST(EmitArm64, ReopensFrame) {
  // EmitArm64 может повторно использовать память кадра SM, но после OPEN_FRAME
  // локальная переменная 0 нового кадра ещё не получила значения от ST.
  ExpectArm64Error(R"([
    {"OPEN_FRAME":{"locals":1,"parameters":0}}, {"CONST":1}, {"ST":{"local":0}},
    {"OPEN_FRAME":{"locals":1,"parameters":0}}, {"LD":{"local":0}}
  ])"_json, "SM instruction 4: uninitialized local variable: 0");
}

TEST(EmitArm64, FrameParameters) {
  // EmitArm64 снимает параметры со стека SM. На пустом стеке брать нечего,
  // а при одном переданном значении доступен только параметр с индексом 0.
  ExpectArm64Error(R"([{"OPEN_FRAME":{"locals":0,"parameters":1}}])"_json,
                   "SM instruction 0: OPEN_FRAME: stack underflow");
  ExpectArm64Error(R"([
    {"CONST":1}, {"OPEN_FRAME":{"locals":0,"parameters":1}}, {"LD":{"parameter":1}}
  ])"_json, "SM instruction 2: parameter index out of bounds: 1");
}

TEST(EmitArm64, RejectsFrameWithJump) {
  // Переход SM обходит OPEN_FRAME. EmitArm64 вычисляет адреса кадра линейно
  // и потому должен отклонить открытие кадра при наличии перехода.
  ExpectArm64Error(R"([
    {"JMP":"end"}, {"OPEN_FRAME":{"locals":1,"parameters":0}}, {"LABEL":"end"}
  ])"_json, "SM instruction 1: ARM64 OPEN_FRAME requires straight-line code");
}

TEST(EmitArm64, ReportsSourceIndex) {
  // LoadSm удаляет метку из IR, но для неподдерживаемой READ генератор
  // EmitArm64 должен указать исходный индекс 2 в SM, включая метку в подсчёт.
  ExpectArm64Error(R"([{"CONST":1},{"LABEL":"here"},"READ"])"_json,
                   R"(SM instruction 2: unsupported ARM64 instruction: "READ")");
}

}
