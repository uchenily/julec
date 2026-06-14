#include "jlc/codegen.hpp"
#include "jlc/parser.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <cstdlib>
#include <system_error>
#include <unistd.h>

namespace {

enum class Mode { Executable, Tokens, Ast, LLVM };

void usage() {
    std::cerr << "usage: jlc [--emit-tokens|--emit-ast|--emit-llvm] [-o output] <file.jule>\n";
}

std::string shellQuote(const std::filesystem::path &path) {
    std::string input = path.string();
    std::string quoted = "'";
    for (char ch : input) {
        if (ch == '\'') {
            quoted += "'\\''";
        } else {
            quoted += ch;
        }
    }
    quoted += "'";
    return quoted;
}

std::filesystem::path defaultOutputFor(const std::filesystem::path &sourcePath) {
    (void)sourcePath;
    return "a.out";
}

void writeLLVMFile(const jlc::Program &program, const std::filesystem::path &sourcePath,
                   const std::filesystem::path &outputPath) {
    std::ofstream out(outputPath);
    if (!out) {
        throw std::runtime_error("failed to open output file: " + outputPath.string());
    }
    jlc::emitLLVM(program, out, sourcePath);
}

void compileExecutable(const jlc::Program &program, const std::filesystem::path &sourcePath,
                       const std::filesystem::path &outputPath) {
    auto tempPath = std::filesystem::temp_directory_path() /
                    ("jlc-" + std::to_string(::getpid()) + ".ll");
    writeLLVMFile(program, sourcePath, tempPath);
    std::error_code ec;
    if (outputPath.has_parent_path()) {
        std::filesystem::create_directories(outputPath.parent_path(), ec);
        if (ec) {
            std::filesystem::remove(tempPath);
            throw std::runtime_error("failed to create output directory: " + ec.message());
        }
    }

    const std::string command =
        "clang " + shellQuote(tempPath) + " -o " + shellQuote(outputPath);
    const int status = std::system(command.c_str());
    std::filesystem::remove(tempPath);
    if (status != 0) {
        throw std::runtime_error("clang failed while linking executable");
    }
}

} // namespace

int main(int argc, char **argv) {
    Mode mode = Mode::Executable;
    std::filesystem::path outputPath;
    std::filesystem::path sourcePath;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--emit-tokens") {
            mode = Mode::Tokens;
        } else if (arg == "--emit-ast") {
            mode = Mode::Ast;
        } else if (arg == "--emit-llvm") {
            mode = Mode::LLVM;
        } else if (arg == "-o") {
            if (++i >= argc) {
                usage();
                return 2;
            }
            outputPath = argv[i];
        } else if (arg.starts_with("-")) {
            usage();
            return 2;
        } else if (sourcePath.empty()) {
            sourcePath = arg;
        } else {
            usage();
            return 2;
        }
    }

    if (sourcePath.empty()) {
        usage();
        return 2;
    }

    try {
        if (mode == Mode::Tokens) {
            jlc::dumpTokens(sourcePath, std::cout);
            return 0;
        }

        auto result = jlc::parsePackage(sourcePath);
        if (mode == Mode::Ast) {
            result.program.dump(std::cout);
        } else if (mode == Mode::LLVM) {
            if (outputPath.empty()) {
                jlc::emitLLVM(result.program, std::cout, sourcePath);
            } else {
                writeLLVMFile(result.program, sourcePath, outputPath);
            }
        } else {
            compileExecutable(result.program, sourcePath,
                              outputPath.empty() ? defaultOutputFor(sourcePath) : outputPath);
        }
    } catch (const std::exception &ex) {
        std::cerr << "jlc: " << ex.what() << '\n';
        return 1;
    }

    return 0;
}
