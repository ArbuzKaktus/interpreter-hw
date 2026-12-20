
#pragma once

#include <iterator>
#include <stddef.h>
#include <string_view>
#include <vector>
#include <algorithm>

class SourceCodeManager {
public:
    explicit SourceCodeManager(std::string_view source)
        : source_(source) {

        line_starts_.push_back(0);

        for (size_t i = 0; i < source.size(); ++i) {
            if (source[i] == '\n') {
                line_starts_.push_back(i + 1);
            }
        }
    }

    [[nodiscard]]
    std::string_view GetLineAt(size_t offset) const {
        if (offset > source_.size())
            return {};

        const auto it = std::ranges::upper_bound(line_starts_, offset);

        size_t start = *std::prev(it);

        size_t end = it == line_starts_.end()
            ? source_.size()
            : *it - 1;

        if (end > start && source_[end - 1] == '\r')
            --end;

        return source_.substr(start, end - start);
    }

    [[nodiscard]]
    size_t GetLineNumber(size_t offset) const {
        const auto it = std::ranges::upper_bound(line_starts_, offset);

        return static_cast<size_t>(it - line_starts_.begin());
    }

    [[nodiscard]]
    size_t GetColumnNumber(size_t offset) const {
        const auto it = std::ranges::upper_bound(line_starts_, offset);

        return offset - *std::prev(it) + 1;
    }

private:
    std::string_view source_;
    std::vector<size_t> line_starts_;
};
