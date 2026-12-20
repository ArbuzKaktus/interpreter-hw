#include "cli/input.h"

#include <cctype>
#include <cstdint>
#include <nlohmann/json.hpp>
#include <ranges>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace {

class InputParser {
 public:
  InputParser(const std::string& text, bool sm) : stream_(text), sm_(sm) {}

  runtime::Input Parse() {
    auto values = Values(kEnd, 0);
    return {std::move(heap_), std::move(values)};
  }

 private:
  static constexpr int kEnd = std::char_traits<char>::eof();
  static constexpr int kMaxDepth = 256;

  int Peek() {
    stream_ >> std::ws;
    return stream_.peek();
  }

  bool Take(int c) {
    if (Peek() != c) return false;
    if (c != kEnd) stream_.get();
    return true;
  }

  runtime::Array Values(int end, int depth) {
    if (depth > kMaxDepth)
      throw std::runtime_error("nesting too deep in --input");
    runtime::Array values;
    if (end != kEnd && Take(end)) return values;
    do {
      values.push_back(Value(end, depth));
    } while (Take(',') || ((end == ']' || end == '}') && Take(';')));
    if (!Take(end)) throw std::runtime_error("unexpected token in --input");
    return values;
  }

  runtime::Value Value(int end, int depth) {
    const int c = Peek();
    if (c == kEnd || c == ',')
      throw std::runtime_error("empty value in --input");
    if (Take('[')) return heap_.Allocate(Values(']', depth + 1));
    if (Take('{')) {
      const auto items = Values('}', depth + 1);
      auto tail = heap_.Allocate(runtime::Sexp{"nil", {}});
      for (const auto& item : std::views::reverse(items)) {
        tail = heap_.Allocate(runtime::Sexp{"cons", {item, tail}});
      }
      return tail;
    }
    if (c == '"') return String();
    if (std::isupper(c)) return Sexp(depth);
    if (end == ']' && std::islower(c)) return PlainText();
    std::int64_t number;
    if ((sm_ && c == '+') || !(stream_ >> number))
      throw std::runtime_error("invalid number in --input");
    if (sm_ && !std::in_range<std::int32_t>(number)) {
      throw std::runtime_error(
          "input value is outside the signed 32-bit range");
    }
    return number;
  }

  runtime::Value PlainText() {
    constexpr std::string_view delimiters = ",;[]{}()\"";
    std::string text;
    while (stream_.peek() != kEnd && !delimiters.contains(stream_.peek()))
      text += static_cast<char>(stream_.get());
    text.erase(text.find_last_not_of(" \t\n\r\f\v") + 1);
    return heap_.Allocate(std::move(text));
  }

  runtime::Value String() {
    nlohmann::json string;
    try {
      stream_ >> string;
    } catch (const nlohmann::json::parse_error&) {
      throw std::runtime_error("invalid string in --input");
    }
    return heap_.Allocate(string.get<std::string>());
  }

  runtime::Value Sexp(int depth) {
    std::string tag;
    while (std::isalnum(stream_.peek()) || stream_.peek() == '_')
      tag += static_cast<char>(stream_.get());
    runtime::Array fields;
    if (Take('(')) fields = Values(')', depth + 1);
    return heap_.Allocate(runtime::Sexp{std::move(tag), std::move(fields)});
  }

  std::istringstream stream_;
  bool sm_;
  runtime::Heap heap_;
};

}  // namespace

runtime::Input ParseInput(const std::string& text, bool sm) {
  if (text.empty()) return {};
  return InputParser(text, sm).Parse();
}
