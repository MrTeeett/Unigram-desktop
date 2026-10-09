#pragma once

#include <optional>

namespace Nx::ServerSync {
[[nodiscard]] std::optional<int> RunSetupHelper(int argc,char *argv[]);
} // namespace Nx::ServerSync
