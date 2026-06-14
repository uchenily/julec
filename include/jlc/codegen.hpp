#pragma once

#include "jlc/ast.hpp"

#include <filesystem>
#include <iosfwd>

namespace jlc {

void emitLLVM(const Program &program, std::ostream &out,
              const std::filesystem::path &sourceName);

} // namespace jlc
