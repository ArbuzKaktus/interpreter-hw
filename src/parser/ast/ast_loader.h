#ifndef HW1_SRC_PARSER_AST_AST_LOADER_H_
#define HW1_SRC_PARSER_AST_AST_LOADER_H_

#include <nlohmann/json_fwd.hpp>

#include "parser/ast/ast.h"

// Builds the AST object tree from playground JSON. Structural errors are
// reported with the same messages the JSON-based compiler used to produce.
StmtPtr LoadProgram(const nlohmann::json& program);

#endif  // HW1_SRC_PARSER_AST_AST_LOADER_H_
