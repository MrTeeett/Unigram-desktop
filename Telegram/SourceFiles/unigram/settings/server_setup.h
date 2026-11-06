#pragma once

#include <optional>

namespace Unigram::ServerSync {
[[nodiscard]] std::optional<int> RunSetupHelper(int argc,char *argv[]);
} // namespace Unigram::ServerSync
