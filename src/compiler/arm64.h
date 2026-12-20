#ifndef HW1_SRC_COMPILER_ARM64_H_
#define HW1_SRC_COMPILER_ARM64_H_

#include <nlohmann/json_fwd.hpp>
#include <string>

std::string EmitArm64(const nlohmann::json& sm);

#endif  // HW1_SRC_COMPILER_ARM64_H_
