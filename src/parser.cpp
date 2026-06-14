#include "jlc/parser.hpp"

#include "JuleBaseVisitor.h"
#include "JuleLexer.h"
#include "JuleParser.h"

#include <antlr4-runtime.h>

#include <fstream>
#include <algorithm>
#include <cstdlib>
#include <set>
#include <stdexcept>

namespace jlc {
namespace {

class ThrowingErrorListener final : public antlr4::BaseErrorListener {
public:
    void syntaxError(antlr4::Recognizer *, antlr4::Token *, size_t line,
                     size_t charPositionInLine, const std::string &msg,
                     std::exception_ptr) override {
        throw std::runtime_error("syntax error at " + std::to_string(line) + ":" +
                                 std::to_string(charPositionInLine) + ": " + msg);
    }
};

std::string readText(const std::filesystem::path &path) {
    std::ifstream in(path);
    if (!in) {
        throw std::runtime_error("failed to open source file: " + path.string());
    }
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::string unquoteString(const std::string &text) {
    std::string out;
    for (size_t i = 1; i + 1 < text.size(); ++i) {
        if (text[i] == '\\' && i + 1 < text.size()) {
            const char escaped = text[++i];
            switch (escaped) {
            case 'n':
                out.push_back('\n');
                break;
            case 't':
                out.push_back('\t');
                break;
            case 'r':
                out.push_back('\r');
                break;
            case '"':
            case '\\':
                out.push_back(escaped);
                break;
            default:
                out.push_back(escaped);
                break;
            }
        } else {
            out.push_back(text[i]);
        }
    }
    return out;
}

std::string moduleAlias(const std::string &modulePath) {
    const auto pos = modulePath.find_last_of('/');
    return pos == std::string::npos ? modulePath : modulePath.substr(pos + 1);
}

std::filesystem::path libraryRoot() {
    if (const char *env = std::getenv("JLC_LIB")) {
        return env;
    }
    return std::filesystem::current_path() / "lib";
}

std::filesystem::path resolveModule(const std::filesystem::path &sourceDir,
                                    const std::string &modulePath) {
    const std::vector<std::filesystem::path> candidates = {
        sourceDir / modulePath,
        sourceDir / (modulePath + ".jule"),
        sourceDir / modulePath / (moduleAlias(modulePath) + ".jule"),
        libraryRoot() / modulePath,
        libraryRoot() / (modulePath + ".jule"),
        libraryRoot() / modulePath / (moduleAlias(modulePath) + ".jule"),
    };
    for (const auto &candidate : candidates) {
        if (std::filesystem::exists(candidate)) {
            return candidate;
        }
    }
    throw std::runtime_error("module not found: " + modulePath);
}

std::vector<std::filesystem::path> packageFiles(const std::filesystem::path &sourcePath) {
    if (!std::filesystem::is_directory(sourcePath)) {
        return {sourcePath};
    }
    std::vector<std::filesystem::path> files;
    for (const auto &entry : std::filesystem::directory_iterator(sourcePath)) {
        if (!entry.is_regular_file()) {
            continue;
        }
        const auto path = entry.path();
        if (path.extension() == ".jule" && !path.filename().string().ends_with("_test.jule")) {
            files.push_back(path);
        }
    }
    std::sort(files.begin(), files.end());
    if (files.empty()) {
        throw std::runtime_error("package has no .jule files: " + sourcePath.string());
    }
    return files;
}

Program parseSourceUnit(const std::filesystem::path &sourcePath) {
    Program program;
    for (const auto &file : packageFiles(sourcePath)) {
        mergeProgram(program, parseFile(file).program);
    }
    return program;
}

void rewriteExprNames(const ExprPtr &expr, const std::set<std::string> &names,
                      const std::string &prefix);

void rewriteStmtNames(const StmtPtr &stmt, const std::set<std::string> &names,
                      const std::string &prefix) {
    if (const auto decl = std::dynamic_pointer_cast<VarDeclStmt>(stmt)) {
        rewriteExprNames(decl->init, names, prefix);
    } else if (const auto assign = std::dynamic_pointer_cast<AssignStmt>(stmt)) {
        rewriteExprNames(assign->value, names, prefix);
    } else if (const auto ret = std::dynamic_pointer_cast<ReturnStmt>(stmt)) {
        rewriteExprNames(ret->value, names, prefix);
    } else if (const auto ifStmt = std::dynamic_pointer_cast<IfStmt>(stmt)) {
        rewriteExprNames(ifStmt->condition, names, prefix);
        for (const auto &child : ifStmt->thenBody) {
            rewriteStmtNames(child, names, prefix);
        }
        for (const auto &child : ifStmt->elseBody) {
            rewriteStmtNames(child, names, prefix);
        }
    } else if (const auto matchStmt = std::dynamic_pointer_cast<MatchStmt>(stmt)) {
        rewriteExprNames(matchStmt->subject, names, prefix);
        for (auto &matchCase : matchStmt->cases) {
            rewriteExprNames(matchCase.condition, names, prefix);
            for (const auto &child : matchCase.body) {
                rewriteStmtNames(child, names, prefix);
            }
        }
    } else if (const auto whileStmt = std::dynamic_pointer_cast<WhileStmt>(stmt)) {
        rewriteExprNames(whileStmt->condition, names, prefix);
        for (const auto &child : whileStmt->body) {
            rewriteStmtNames(child, names, prefix);
        }
    } else if (const auto block = std::dynamic_pointer_cast<BlockStmt>(stmt)) {
        for (const auto &child : block->body) {
            rewriteStmtNames(child, names, prefix);
        }
    } else if (const auto exprStmt = std::dynamic_pointer_cast<ExprStmt>(stmt)) {
        rewriteExprNames(exprStmt->expr, names, prefix);
    }
}

void rewriteExprNames(const ExprPtr &expr, const std::set<std::string> &names,
                      const std::string &prefix) {
    if (!expr) {
        return;
    }
    if (const auto name = std::dynamic_pointer_cast<NameExpr>(expr)) {
        if (names.contains(name->name)) {
            name->name = prefix + "::" + name->name;
        }
    } else if (const auto unary = std::dynamic_pointer_cast<UnaryExpr>(expr)) {
        rewriteExprNames(unary->operand, names, prefix);
    } else if (const auto binary = std::dynamic_pointer_cast<BinaryExpr>(expr)) {
        rewriteExprNames(binary->lhs, names, prefix);
        rewriteExprNames(binary->rhs, names, prefix);
    } else if (const auto call = std::dynamic_pointer_cast<CallExpr>(expr)) {
        rewriteExprNames(call->callee, names, prefix);
        for (const auto &arg : call->args) {
            rewriteExprNames(arg, names, prefix);
        }
    } else if (const auto index = std::dynamic_pointer_cast<IndexExpr>(expr)) {
        rewriteExprNames(index->collection, names, prefix);
        rewriteExprNames(index->index, names, prefix);
    } else if (const auto array = std::dynamic_pointer_cast<ArrayExpr>(expr)) {
        for (const auto &element : array->elements) {
            rewriteExprNames(element, names, prefix);
        }
    } else if (const auto function = std::dynamic_pointer_cast<FunctionExpr>(expr)) {
        for (const auto &stmt : function->body) {
            rewriteStmtNames(stmt, names, prefix);
        }
    }
}

void prefixFunctionNames(Program &program, const std::string &prefix) {
    std::set<std::string> functionNames;
    for (const auto &function : program.functions) {
        functionNames.insert(function.name);
    }
    for (auto &function : program.functions) {
        for (const auto &stmt : function.body) {
            rewriteStmtNames(stmt, functionNames, prefix);
        }
    }
    for (auto &function : program.functions) {
        function.name = prefix + "::" + function.name;
    }
}

class AstBuilder final : public JuleBaseVisitor {
public:
    std::any visitProgram(JuleParser::ProgramContext *ctx) override {
        Program program;
        for (auto *decl : ctx->topDecl()) {
            if (decl->useDecl()) {
                program.uses.push_back(std::any_cast<std::string>(visit(decl->useDecl())));
            } else if (decl->structDecl()) {
                program.structs.push_back(std::any_cast<StructDecl>(visit(decl->structDecl())));
            } else if (decl->enumDecl()) {
                program.enums.push_back(std::any_cast<EnumDecl>(visit(decl->enumDecl())));
            } else if (decl->traitDecl()) {
                program.traits.push_back(std::any_cast<TraitDecl>(visit(decl->traitDecl())));
            } else if (decl->typeDecl()) {
                program.types.push_back(std::any_cast<TypeDecl>(visit(decl->typeDecl())));
            } else if (decl->implDecl()) {
                program.impls.push_back(std::any_cast<ImplDecl>(visit(decl->implDecl())));
            } else {
                program.functions.push_back(std::any_cast<FunctionDecl>(visit(decl)));
            }
        }
        return program;
    }

    std::any visitTopDecl(JuleParser::TopDeclContext *ctx) override {
        if (ctx->useDecl()) {
            return visit(ctx->useDecl());
        }
        if (ctx->structDecl()) {
            return visit(ctx->structDecl());
        }
        if (ctx->enumDecl()) {
            return visit(ctx->enumDecl());
        }
        if (ctx->traitDecl()) {
            return visit(ctx->traitDecl());
        }
        if (ctx->typeDecl()) {
            return visit(ctx->typeDecl());
        }
        if (ctx->implDecl()) {
            return visit(ctx->implDecl());
        }
        return visit(ctx->functionDecl());
    }

    std::any visitUseDecl(JuleParser::UseDeclContext *ctx) override {
        return unquoteString(ctx->STRING_LITERAL()->getText());
    }

    std::any visitStructDecl(JuleParser::StructDeclContext *ctx) override {
        StructDecl decl;
        decl.name = ctx->IDENT()->getText();
        for (auto *field : ctx->fieldDecl()) {
            decl.fields.push_back({field->IDENT()->getText(), typeFromName(field->type()->getText())});
        }
        return decl;
    }

    std::any visitEnumDecl(JuleParser::EnumDeclContext *ctx) override {
        EnumDecl decl;
        decl.name = ctx->IDENT()->getText();
        decl.backingType = ctx->typeAnnotation()
                               ? typeFromName(ctx->typeAnnotation()->type()->getText())
                               : Type{TypeKind::Int, "int"};
        for (auto *memberCtx : ctx->enumMember()) {
            ExprPtr value;
            if (memberCtx->expression()) {
                value = std::any_cast<ExprPtr>(visit(memberCtx->expression()));
            }
            decl.members.push_back({memberCtx->IDENT()->getText(), std::move(value)});
        }
        return decl;
    }

    std::any visitTraitDecl(JuleParser::TraitDeclContext *ctx) override {
        TraitDecl decl;
        decl.name = ctx->IDENT()->getText();
        for (auto *member : ctx->traitMember()) {
            if (member->functionSignature()) {
                decl.methods.push_back(buildFunctionSignature(member->functionSignature()));
            } else if (member->type()) {
                decl.inherits.push_back(typeFromName(member->type()->getText()));
            }
        }
        return decl;
    }

    std::any visitTypeDecl(JuleParser::TypeDeclContext *ctx) override {
        return TypeDecl{ctx->IDENT()->getText(), typeFromName(ctx->type()->getText())};
    }

    std::any visitImplDecl(JuleParser::ImplDeclContext *ctx) override {
        ImplDecl decl;
        decl.traitType = typeFromName(ctx->type(0)->getText());
        decl.targetType = ctx->FOR() ? typeFromName(ctx->type(1)->getText()) : Type{TypeKind::Void, ""};
        for (auto *method : ctx->functionDecl()) {
            decl.methods.push_back(std::any_cast<FunctionDecl>(visit(method)));
        }
        return decl;
    }

    std::any visitFunctionDecl(JuleParser::FunctionDeclContext *ctx) override {
        FunctionDecl function;
        function.name = ctx->IDENT()->getText();
        function.returnType = ctx->typeAnnotation()
                                  ? typeFromName(ctx->typeAnnotation()->type()->getText())
                                  : Type{TypeKind::Void, "void"};
        if (ctx->parameterList()) {
            for (auto *paramCtx : ctx->parameterList()->parameter()) {
                function.params.push_back(buildParameter(paramCtx));
            }
        }
        function.body = buildBlock(ctx->block());
        return function;
    }

    std::any visitStatement(JuleParser::StatementContext *ctx) override {
        if (ctx->variableDecl()) {
            return visit(ctx->variableDecl());
        }
        if (ctx->assignment()) {
            return visit(ctx->assignment());
        }
        if (ctx->returnStmt()) {
            return visit(ctx->returnStmt());
        }
        if (ctx->ifStmt()) {
            return visit(ctx->ifStmt());
        }
        if (ctx->matchStmt()) {
            return visit(ctx->matchStmt());
        }
        if (ctx->whileStmt()) {
            return visit(ctx->whileStmt());
        }
        if (ctx->blockStmt()) {
            return visit(ctx->blockStmt());
        }
        return visit(ctx->exprStmt());
    }

    std::any visitVariableDecl(JuleParser::VariableDeclContext *ctx) override {
        Type type = ctx->type() ? typeFromName(ctx->type()->getText()) : Type{TypeKind::Void, ""};
        return StmtPtr(std::make_shared<VarDeclStmt>(
            ctx->MUT() != nullptr, ctx->IDENT()->getText(), type,
            std::any_cast<ExprPtr>(visit(ctx->expression()))));
    }

    std::any visitAssignment(JuleParser::AssignmentContext *ctx) override {
        return StmtPtr(std::make_shared<AssignStmt>(
            ctx->IDENT()->getText(), std::any_cast<ExprPtr>(visit(ctx->expression()))));
    }

    std::any visitReturnStmt(JuleParser::ReturnStmtContext *ctx) override {
        ExprPtr value;
        if (ctx->expression()) {
            value = std::any_cast<ExprPtr>(visit(ctx->expression()));
        }
        return StmtPtr(std::make_shared<ReturnStmt>(std::move(value)));
    }

    std::any visitIfStmt(JuleParser::IfStmtContext *ctx) override {
        std::vector<StmtPtr> elseBody;
        if (ctx->ELSE()) {
            if (ctx->ifStmt()) {
                elseBody.push_back(std::any_cast<StmtPtr>(visit(ctx->ifStmt())));
            } else {
                elseBody = buildBlock(ctx->block(1));
            }
        }
        return StmtPtr(std::make_shared<IfStmt>(
            std::any_cast<ExprPtr>(visit(ctx->expression())),
            buildBlock(ctx->block(0)), std::move(elseBody)));
    }

    std::any visitMatchStmt(JuleParser::MatchStmtContext *ctx) override {
        ExprPtr subject;
        if (ctx->expression()) {
            subject = std::any_cast<ExprPtr>(visit(ctx->expression()));
        }
        std::vector<MatchCase> cases;
        for (auto *caseCtx : ctx->matchCase()) {
            ExprPtr condition;
            if (caseCtx->expression()) {
                condition = std::any_cast<ExprPtr>(visit(caseCtx->expression()));
            }
            std::vector<StmtPtr> body;
            for (auto *stmt : caseCtx->statement()) {
                body.push_back(std::any_cast<StmtPtr>(visit(stmt)));
            }
            cases.push_back({std::move(condition), std::move(body)});
        }
        return StmtPtr(std::make_shared<MatchStmt>(std::move(subject), std::move(cases)));
    }

    std::any visitWhileStmt(JuleParser::WhileStmtContext *ctx) override {
        return StmtPtr(std::make_shared<WhileStmt>(
            std::any_cast<ExprPtr>(visit(ctx->expression())), buildBlock(ctx->block())));
    }

    std::any visitBlockStmt(JuleParser::BlockStmtContext *ctx) override {
        return StmtPtr(std::make_shared<BlockStmt>(buildBlock(ctx->block())));
    }

    std::any visitExprStmt(JuleParser::ExprStmtContext *ctx) override {
        return StmtPtr(std::make_shared<ExprStmt>(std::any_cast<ExprPtr>(visit(ctx->expression()))));
    }

    std::any visitExpression(JuleParser::ExpressionContext *ctx) override {
        return visit(ctx->logicalOr());
    }

    std::any visitLogicalOr(JuleParser::LogicalOrContext *ctx) override {
        return buildLeftAssociative(ctx->logicalAnd(), ctx->OR_OR());
    }

    std::any visitLogicalAnd(JuleParser::LogicalAndContext *ctx) override {
        return buildLeftAssociative(ctx->equality(), ctx->AND_AND());
    }

    std::any visitEquality(JuleParser::EqualityContext *ctx) override {
        std::vector<antlr4::tree::TerminalNode *> ops;
        auto equal = ctx->EQUAL();
        auto notEqual = ctx->NOT_EQUAL();
        ops.insert(ops.end(), equal.begin(), equal.end());
        ops.insert(ops.end(), notEqual.begin(), notEqual.end());
        return buildLeftAssociative(ctx->comparison(), sortedOperators(ops));
    }

    std::any visitComparison(JuleParser::ComparisonContext *ctx) override {
        std::vector<antlr4::tree::TerminalNode *> ops;
        auto less = ctx->LESS();
        auto lessEqual = ctx->LESS_EQUAL();
        auto greater = ctx->GREATER();
        auto greaterEqual = ctx->GREATER_EQUAL();
        ops.insert(ops.end(), less.begin(), less.end());
        ops.insert(ops.end(), lessEqual.begin(), lessEqual.end());
        ops.insert(ops.end(), greater.begin(), greater.end());
        ops.insert(ops.end(), greaterEqual.begin(), greaterEqual.end());
        return buildLeftAssociative(ctx->additive(), sortedOperators(ops));
    }

    std::any visitAdditive(JuleParser::AdditiveContext *ctx) override {
        std::vector<antlr4::tree::TerminalNode *> ops;
        auto plus = ctx->PLUS();
        auto minus = ctx->MINUS();
        ops.insert(ops.end(), plus.begin(), plus.end());
        ops.insert(ops.end(), minus.begin(), minus.end());
        return buildLeftAssociative(ctx->multiplicative(), sortedOperators(ops));
    }

    std::any visitMultiplicative(JuleParser::MultiplicativeContext *ctx) override {
        std::vector<antlr4::tree::TerminalNode *> ops;
        auto star = ctx->STAR();
        auto slash = ctx->SLASH();
        auto percent = ctx->PERCENT();
        ops.insert(ops.end(), star.begin(), star.end());
        ops.insert(ops.end(), slash.begin(), slash.end());
        ops.insert(ops.end(), percent.begin(), percent.end());
        return buildLeftAssociative(ctx->unary(), sortedOperators(ops));
    }

    std::any visitUnary(JuleParser::UnaryContext *ctx) override {
        if (ctx->unary()) {
            return ExprPtr(std::make_shared<UnaryExpr>(ctx->children.front()->getText(),
                                                       std::any_cast<ExprPtr>(visit(ctx->unary()))));
        }
        return visit(ctx->call());
    }

    std::any visitCall(JuleParser::CallContext *ctx) override {
        ExprPtr expr = std::any_cast<ExprPtr>(visit(ctx->primary()));
        size_t argIndex = 0;
        size_t childIndex = 1;
        while (childIndex < ctx->children.size()) {
            const std::string marker = ctx->children[childIndex]->getText();
            if (marker == "(") {
                std::vector<ExprPtr> args;
                if (argIndex < ctx->argumentList().size()) {
                    for (auto *argCtx : ctx->argumentList(argIndex)->expression()) {
                        args.push_back(std::any_cast<ExprPtr>(visit(argCtx)));
                    }
                    ++argIndex;
                }
                expr = std::make_shared<CallExpr>(std::move(expr), std::move(args));
                childIndex += 3;
            } else if (marker == "[") {
                auto *indexExpr = dynamic_cast<JuleParser::ExpressionContext *>(ctx->children[childIndex + 1]);
                expr = std::make_shared<IndexExpr>(std::move(expr),
                                                   std::any_cast<ExprPtr>(visit(indexExpr)));
                childIndex += 3;
            } else {
                ++childIndex;
            }
        }
        return expr;
    }

    std::any visitPrimary(JuleParser::PrimaryContext *ctx) override {
        if (ctx->INT_LITERAL()) {
            return ExprPtr(std::make_shared<IntExpr>(std::stoll(ctx->INT_LITERAL()->getText())));
        }
        if (ctx->STRING_LITERAL()) {
            return ExprPtr(std::make_shared<StringExpr>(unquoteString(ctx->STRING_LITERAL()->getText())));
        }
        if (ctx->TRUE()) {
            return ExprPtr(std::make_shared<BoolExpr>(true));
        }
        if (ctx->FALSE()) {
            return ExprPtr(std::make_shared<BoolExpr>(false));
        }
        if (ctx->arrayLiteral()) {
            return visit(ctx->arrayLiteral());
        }
        if (ctx->functionLiteral()) {
            return visit(ctx->functionLiteral());
        }
        if (ctx->qualifiedName()) {
            return ExprPtr(std::make_shared<NameExpr>(ctx->qualifiedName()->getText()));
        }
        return visit(ctx->expression());
    }

    std::any visitFunctionLiteral(JuleParser::FunctionLiteralContext *ctx) override {
        std::vector<Parameter> params;
        if (ctx->parameterList()) {
            for (auto *paramCtx : ctx->parameterList()->parameter()) {
                params.push_back(buildParameter(paramCtx));
            }
        }
        Type returnType = ctx->typeAnnotation()
                              ? typeFromName(ctx->typeAnnotation()->type()->getText())
                              : Type{TypeKind::Void, "void"};
        return ExprPtr(std::make_shared<FunctionExpr>(std::move(params), returnType,
                                                      buildBlock(ctx->block())));
    }

    std::any visitArrayLiteral(JuleParser::ArrayLiteralContext *ctx) override {
        std::vector<ExprPtr> elements;
        if (ctx->argumentList()) {
            for (auto *element : ctx->argumentList()->expression()) {
                elements.push_back(std::any_cast<ExprPtr>(visit(element)));
            }
        }
        return ExprPtr(std::make_shared<ArrayExpr>(std::move(elements)));
    }

private:
    FunctionDecl buildFunctionSignature(JuleParser::FunctionSignatureContext *ctx) {
        FunctionDecl function;
        function.name = ctx->IDENT()->getText();
        function.returnType = ctx->typeAnnotation()
                                  ? typeFromName(ctx->typeAnnotation()->type()->getText())
                                  : Type{TypeKind::Void, "void"};
        if (ctx->parameterList()) {
            for (auto *paramCtx : ctx->parameterList()->parameter()) {
                function.params.push_back(buildParameter(paramCtx));
            }
        }
        return function;
    }

    Parameter buildParameter(JuleParser::ParameterContext *ctx) {
        if (ctx->receiverParameter()) {
            return {ctx->receiverParameter()->getText(), Type{TypeKind::User, "self"}};
        }
        return {ctx->IDENT()->getText(), typeFromName(ctx->type()->getText())};
    }

    std::vector<StmtPtr> buildBlock(JuleParser::BlockContext *ctx) {
        std::vector<StmtPtr> body;
        for (auto *stmt : ctx->statement()) {
            body.push_back(std::any_cast<StmtPtr>(visit(stmt)));
        }
        return body;
    }

    template <class ContextT>
    ExprPtr buildLeftAssociative(const std::vector<ContextT *> &operands,
                                 std::vector<antlr4::tree::TerminalNode *> ops) {
        ExprPtr expr = std::any_cast<ExprPtr>(visit(operands.front()));
        for (size_t i = 0; i < ops.size(); ++i) {
            expr = std::make_shared<BinaryExpr>(
                ops[i]->getText(), std::move(expr),
                std::any_cast<ExprPtr>(visit(operands[i + 1])));
        }
        return expr;
    }

    static std::vector<antlr4::tree::TerminalNode *>
    sortedOperators(std::vector<antlr4::tree::TerminalNode *> ops) {
        std::sort(ops.begin(), ops.end(), [](const auto *lhs, const auto *rhs) {
            return lhs->getSymbol()->getTokenIndex() < rhs->getSymbol()->getTokenIndex();
        });
        return ops;
    }
};

} // namespace

void dumpTokens(const std::filesystem::path &sourcePath, std::ostream &out) {
    antlr4::ANTLRInputStream input(readText(sourcePath));
    JuleLexer lexer(&input);
    ThrowingErrorListener errors;
    lexer.removeErrorListeners();
    lexer.addErrorListener(&errors);
    for (auto token = lexer.nextToken(); token->getType() != antlr4::Token::EOF;
         token = lexer.nextToken()) {
        out << lexer.getVocabulary().getSymbolicName(token->getType()) << " `"
            << token->getText() << "` at " << token->getLine() << ':'
            << token->getCharPositionInLine() << '\n';
    }
}

ParseResult parseFile(const std::filesystem::path &sourcePath) {
    antlr4::ANTLRInputStream input(readText(sourcePath));
    JuleLexer lexer(&input);
    antlr4::CommonTokenStream tokens(&lexer);
    JuleParser parser(&tokens);
    ThrowingErrorListener errors;
    lexer.removeErrorListeners();
    parser.removeErrorListeners();
    lexer.addErrorListener(&errors);
    parser.addErrorListener(&errors);

    auto *tree = parser.program();
    AstBuilder builder;
    return {std::any_cast<Program>(builder.visit(tree))};
}

Program parsePackageImpl(const std::filesystem::path &sourcePath,
                         std::set<std::filesystem::path> &seen,
                         const std::string &modulePrefix) {
    const auto canonical = std::filesystem::weakly_canonical(sourcePath);
    if (seen.contains(canonical)) {
        return {};
    }
    seen.insert(canonical);

    Program program = parseSourceUnit(canonical);
    Program merged;
    const auto sourceDir = std::filesystem::is_directory(canonical) ? canonical : canonical.parent_path();
    for (const auto &use : program.uses) {
        auto moduleFile = resolveModule(sourceDir, use);
        Program moduleProgram = parsePackageImpl(moduleFile, seen, moduleAlias(use));
        mergeProgram(merged, std::move(moduleProgram));
    }
    if (!modulePrefix.empty()) {
        prefixFunctionNames(program, modulePrefix);
        program.uses.clear();
    }
    mergeProgram(merged, std::move(program));
    return merged;
}

ParseResult parsePackage(const std::filesystem::path &sourcePath) {
    std::set<std::filesystem::path> seen;
    return {parsePackageImpl(sourcePath, seen, "")};
}

} // namespace jlc
