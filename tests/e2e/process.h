#pragma once

#include <gtest/gtest.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

#ifndef _WIN32
#include <sys/wait.h>
#endif

namespace fs = std::filesystem;

class ProcessTest : public testing::Test {
 protected:
  fs::path data = TEST_DATA_DIR;
  fs::path interpreter = TEST_INTERPRETER;
  fs::path compiler = TEST_COMPILER;
  fs::path temp;

  void SetUp() override {
    std::random_device random;
    for (int attempt = 0; attempt < 10; ++attempt) {
      auto candidate = fs::temp_directory_path() /
                       ("l0-test-" + std::to_string(random()));
      if (fs::create_directory(candidate)) {
        temp = candidate;
        return;
      }
    }
    FAIL() << "Cannot create a temporary directory";
  }

  void TearDown() override {
    if (!temp.empty()) fs::remove_all(temp);
  }

  static std::string Read(const fs::path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("Cannot open " + path.string());
    return {std::istreambuf_iterator<char>(input), {}};
  }

  int Run(const fs::path& executable, const std::vector<std::string>& args,
          const fs::path& output) const {
    auto command = Quote(executable.string());
    for (const auto& arg : args) command += " " + Quote(arg);
    command += " > " + Quote(output.string()) + " 2> " +
               Quote((temp / "stderr.txt").string());
#ifdef _WIN32
    return std::system(("\"" + command + "\"").c_str());
#else
    const int status = std::system(command.c_str());
    return status >= 0 && WIFEXITED(status) ? WEXITSTATUS(status) : -1;
#endif
  }

 private:
  static std::string Quote(const std::string& value) {
#ifdef _WIN32
    if (value.find_first_of("%\r\n") != std::string::npos)
      throw std::runtime_error("Unsupported cmd.exe argument");
    std::string quoted = "\"";
    std::size_t slashes = 0;
    for (char c : value) {
      if (c == '\\') {
        ++slashes;
      } else {
        quoted.append(c == '"' ? 2 * slashes + 1 : slashes, '\\');
        quoted += c;
        slashes = 0;
      }
    }
    quoted.append(2 * slashes, '\\');
    return quoted + '"';
#else
    std::string quoted = "'";
    for (char c : value) {
      if (c == '\'') quoted += "'\\''";
      else quoted += c;
    }
    return quoted + "'";
#endif
  }
};
