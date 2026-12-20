#ifndef HW1_SRC_PARSER_AST_AST_LOADER_H_
#define HW1_SRC_PARSER_AST_AST_LOADER_H_

#include <nlohmann/json_fwd.hpp>

#include "parser/ast/ast.h"

StmtPtr LoadProgram(const nlohmann::json& program);

#endif  // HW1_SRC_PARSER_AST_AST_LOADER_H_
