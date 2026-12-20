#pragma once

#include <iosfwd>
#include <nlohmann/json_fwd.hpp>

#include "parser/ast/ast.h"

// Parses .l0 source text into the playground JSON AST.
nlohmann::json ParseSource(std::istream& source);

// Renders an already built AST object tree into the playground JSON AST.
nlohmann::json EmitJson(const StmtPtr& program);
