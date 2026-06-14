#include "jlc/codegen.hpp"
#include "jlc/parser.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

enum class Mode { Tokens, Ast, LLVM };

void usage() {
    std::cerr << "usage: jlc (--emit-tokens|--emit-ast|--emit-llvm) [-o output] <file.jule>\n";
}

} // namespace

int main(int argc, char **argv) {
    if (argc < 3 || argc > 5) {
        usage();
        return 2;
    }

    const std::string modeArg = argv[1];
    std::filesystem::path outputPath;
    std::filesystem::path sourcePath;
    if (argc == 5 && std::string(argv[2]) == "-o") {
        outputPath = argv[3];
        sourcePath = argv[4];
    } else if (argc == 3) {
        sourcePath = argv[2];
    } else {
        usage();
        return 2;
    }

    Mode mode;
    if (modeArg == "--emit-tokens") {
        mode = Mode::Tokens;
    } else if (modeArg == "--emit-ast") {
        mode = Mode::Ast;
    } else if (modeArg == "--emit-llvm") {
        mode = Mode::LLVM;
    } else {
        usage();
        return 2;
    }

    try {
        if (mode == Mode::Tokens) {
            jlc::dumpTokens(sourcePath, std::cout);
            return 0;
        }

        auto result = jlc::parseFile(sourcePath);
        if (mode == Mode::Ast) {
            result.program.dump(std::cout);
        } else {
            if (outputPath.empty()) {
                jlc::emitLLVM(result.program, std::cout, sourcePath);
            } else {
                std::ofstream out(outputPath);
                if (!out) {
                    throw std::runtime_error("failed to open output file: " + outputPath.string());
                }
                jlc::emitLLVM(result.program, out, sourcePath);
            }
        }
    } catch (const std::exception &ex) {
        std::cerr << "jlc: " << ex.what() << '\n';
        return 1;
    }

    return 0;
}
