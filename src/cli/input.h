#ifndef HW1_SRC_CLI_INPUT_H_
#define HW1_SRC_CLI_INPUT_H_

#include <string>

#include "vm/vm.h"

runtime::Input ParseInput(const std::string& text, bool sm);

#endif  // HW1_SRC_CLI_INPUT_H_
