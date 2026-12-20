#pragma once

#include <iosfwd>
#include <nlohmann/json_fwd.hpp>

nlohmann::json ParseSource(std::istream& source);
