#pragma once

#include "jlc/ast.hpp"

#include <filesystem>
#include <iosfwd>

namespace jlc {

struct ParseResult {
    Program program;
};

void dumpTokens(const std::filesystem::path &sourcePath, std::ostream &out);
ParseResult parseFile(const std::filesystem::path &sourcePath);
ParseResult parsePackage(const std::filesystem::path &sourcePath);

} // namespace jlc
