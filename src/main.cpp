#include "jlc/parser.hpp"

#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

enum class Mode { Tokens, Ast };

void usage() {
    std::cerr << "usage: jlc (--emit-tokens|--emit-ast) <file.jule>\n";
}

} // namespace

int main(int argc, char **argv) {
    if (argc != 3) {
        usage();
        return 2;
    }

    const std::string modeArg = argv[1];
    const std::filesystem::path sourcePath = argv[2];
    Mode mode;
    if (modeArg == "--emit-tokens") {
        mode = Mode::Tokens;
    } else if (modeArg == "--emit-ast") {
        mode = Mode::Ast;
    } else {
        usage();
        return 2;
    }

    try {
        if (mode == Mode::Tokens) {
            jlc::dumpTokens(sourcePath, std::cout);
        } else {
            auto result = jlc::parseFile(sourcePath);
            result.program.dump(std::cout);
        }
    } catch (const std::exception &ex) {
        std::cerr << "jlc: " << ex.what() << '\n';
        return 1;
    }

    return 0;
}
