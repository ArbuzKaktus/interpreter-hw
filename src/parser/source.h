#pragma once

#include <iosfwd>
#include <nlohmann/json_fwd.hpp>

#include "parser/ast/ast.h"

nlohmann::json ParseSource(std::istream& source);

nlohmann::json EmitJson(const StmtPtr& program);
