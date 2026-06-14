#include "jlc/codegen.hpp"

#include <llvm/IR/BasicBlock.h>
#include <llvm/IR/Constants.h>
#include <llvm/IR/DerivedTypes.h>
#include <llvm/IR/Function.h>
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/LLVMContext.h>
#include <llvm/IR/Module.h>
#include <llvm/IR/Verifier.h>
#include <llvm/TargetParser/Host.h>
#include <llvm/Support/raw_ostream.h>

#include <sstream>
#include <stdexcept>
#include <optional>
#include <unordered_map>
#include <vector>

namespace jlc {
namespace {

class Codegen final {
public:
    explicit Codegen(const std::filesystem::path &sourceName)
        : module(sourceName.string(), context), builder(context) {
        module.setTargetTriple(llvm::sys::getDefaultTargetTriple());
    }

    void generate(const Program &program) {
        collectEnums(program);
        declareFunctions(program);
        for (const auto &function : program.functions) {
            generateFunction(function);
        }
        std::string error;
        llvm::raw_string_ostream errors(error);
        if (llvm::verifyModule(module, &errors)) {
            throw std::runtime_error("invalid LLVM module:\n" + errors.str());
        }
    }

    void print(std::ostream &out) {
        std::string text;
        llvm::raw_string_ostream stream(text);
        module.print(stream, nullptr);
        out << stream.str();
    }

private:
    struct Symbol {
        llvm::AllocaInst *alloca = nullptr;
        llvm::Type *type = nullptr;
        llvm::ArrayType *arrayType = nullptr;
        size_t arrayLength = 0;
    };

    llvm::Type *llvmType(Type type) {
        switch (type.kind) {
        case TypeKind::Void:
            return llvm::Type::getVoidTy(context);
        case TypeKind::Int:
            return llvm::Type::getInt64Ty(context);
        case TypeKind::Bool:
            return llvm::Type::getInt1Ty(context);
        case TypeKind::String:
            return llvm::PointerType::getUnqual(context);
        case TypeKind::User:
            throw std::runtime_error("user-defined types are not supported by LLVM codegen yet: " +
                                     type.name);
        }
        throw std::runtime_error("unknown type");
    }

    llvm::Type *returnTypeFor(const FunctionDecl &function) {
        if (function.name == "main" && function.returnType.kind == TypeKind::Void) {
            return llvm::Type::getInt32Ty(context);
        }
        return llvmType(function.returnType);
    }

    void declareFunctions(const Program &program) {
        for (const auto &function : program.functions) {
            std::vector<llvm::Type *> params;
            for (const auto &param : function.params) {
                params.push_back(llvmType(param.type));
            }
            auto *type = llvm::FunctionType::get(returnTypeFor(function), params, false);
            auto *llvmFunction = llvm::Function::Create(
                type, llvm::Function::ExternalLinkage, function.name, module);
            size_t index = 0;
            for (auto &arg : llvmFunction->args()) {
                arg.setName(function.params[index++].name);
            }
        }
    }

    void collectEnums(const Program &program) {
        for (const auto &enumDecl : program.enums) {
            if (enumDecl.backingType.kind != TypeKind::Int) {
                throw std::runtime_error("only integer enums are supported by codegen");
            }
            std::int64_t previous = 0;
            bool hasPrevious = false;
            for (size_t i = 0; i < enumDecl.members.size(); ++i) {
                const auto &member = enumDecl.members[i];
                std::int64_t value = 0;
                if (member.value) {
                    value = evalConstInt(*member.value, static_cast<std::int64_t>(i));
                } else if (hasPrevious) {
                    value = previous;
                } else {
                    value = static_cast<std::int64_t>(i);
                }
                previous = value;
                hasPrevious = true;
                enumConstants[enumDecl.name + "." + member.name] = value;
            }
        }
    }

    void generateFunction(const FunctionDecl &function) {
        currentFunction = module.getFunction(function.name);
        if (!currentFunction) {
            throw std::runtime_error("internal error: missing function " + function.name);
        }
        auto *entry = llvm::BasicBlock::Create(context, "entry", currentFunction);
        builder.SetInsertPoint(entry);
        scopes.clear();
        pushScope();

        size_t paramIndex = 0;
        for (auto &arg : currentFunction->args()) {
            auto *alloca = createEntryAlloca(arg.getType(), arg.getName().str());
            builder.CreateStore(&arg, alloca);
            scopes.back()[function.params[paramIndex++].name] = {alloca, arg.getType()};
        }

        for (const auto &stmt : function.body) {
            generateStmt(*stmt);
            if (builder.GetInsertBlock()->getTerminator()) {
                break;
            }
        }

        if (!builder.GetInsertBlock()->getTerminator()) {
            if (function.name == "main" && function.returnType.kind == TypeKind::Void) {
                builder.CreateRet(llvm::ConstantInt::get(llvm::Type::getInt32Ty(context), 0));
            } else if (function.returnType.kind == TypeKind::Void) {
                builder.CreateRetVoid();
            } else {
                builder.CreateRet(llvm::Constant::getNullValue(returnTypeFor(function)));
            }
        }

        currentFunction = nullptr;
        scopes.clear();
    }

    void generateStmt(const Stmt &stmt) {
        if (const auto *ret = dynamic_cast<const ReturnStmt *>(&stmt)) {
            if (ret->value) {
                if (currentFunction->getReturnType()->isVoidTy()) {
                    throw std::runtime_error("void function cannot return a value");
                }
                builder.CreateRet(castValue(generateExpr(*ret->value), currentFunction->getReturnType()));
            } else {
                if (currentFunction->getReturnType()->isVoidTy()) {
                    builder.CreateRetVoid();
                } else {
                    builder.CreateRet(llvm::Constant::getNullValue(currentFunction->getReturnType()));
                }
            }
            return;
        }
        if (const auto *decl = dynamic_cast<const VarDeclStmt *>(&stmt)) {
            if (const auto *array = dynamic_cast<const ArrayExpr *>(decl->init.get())) {
                if (decl->type.kind != TypeKind::Void) {
                    throw std::runtime_error("explicit array types are not supported yet");
                }
                auto [alloca, arrayType] = generateArrayStorage(*array, decl->name);
                scopes.back()[decl->name] = {
                    alloca, llvm::PointerType::getUnqual(context), arrayType, array->elements.size()};
                return;
            }
            llvm::Value *init = generateExpr(*decl->init);
            llvm::Type *storageType = decl->type.kind == TypeKind::Void ? init->getType() : llvmType(decl->type);
            auto *alloca = createEntryAlloca(storageType, decl->name);
            builder.CreateStore(castValue(init, storageType), alloca);
            scopes.back()[decl->name] = {alloca, storageType};
            return;
        }
        if (const auto *assign = dynamic_cast<const AssignStmt *>(&stmt)) {
            Symbol symbol = lookup(assign->name);
            builder.CreateStore(castValue(generateExpr(*assign->value), symbol.type), symbol.alloca);
            return;
        }
        if (const auto *ifStmt = dynamic_cast<const IfStmt *>(&stmt)) {
            generateIf(*ifStmt);
            return;
        }
        if (const auto *matchStmt = dynamic_cast<const MatchStmt *>(&stmt)) {
            generateMatch(*matchStmt);
            return;
        }
        if (const auto *whileStmt = dynamic_cast<const WhileStmt *>(&stmt)) {
            generateWhile(*whileStmt);
            return;
        }
        if (const auto *block = dynamic_cast<const BlockStmt *>(&stmt)) {
            generateBlock(block->body);
            return;
        }
        if (const auto *expr = dynamic_cast<const ExprStmt *>(&stmt)) {
            (void)generateExpr(*expr->expr);
            return;
        }
        throw std::runtime_error("unsupported statement");
    }

    void generateBlock(const std::vector<StmtPtr> &body) {
        pushScope();
        for (const auto &stmt : body) {
            generateStmt(*stmt);
            if (builder.GetInsertBlock()->getTerminator()) {
                break;
            }
        }
        popScope();
    }

    void generateIf(const IfStmt &stmt) {
        llvm::Value *condition = castValue(generateExpr(*stmt.condition), llvm::Type::getInt1Ty(context));
        auto *thenBlock = llvm::BasicBlock::Create(context, "if.then", currentFunction);
        auto *elseBlock = llvm::BasicBlock::Create(context, "if.else");
        auto *mergeBlock = llvm::BasicBlock::Create(context, "if.end");
        builder.CreateCondBr(condition, thenBlock, elseBlock);

        builder.SetInsertPoint(thenBlock);
        generateBlock(stmt.thenBody);
        if (!builder.GetInsertBlock()->getTerminator()) {
            builder.CreateBr(mergeBlock);
        }

        currentFunction->insert(currentFunction->end(), elseBlock);
        builder.SetInsertPoint(elseBlock);
        if (!stmt.elseBody.empty()) {
            generateBlock(stmt.elseBody);
        }
        if (!builder.GetInsertBlock()->getTerminator()) {
            builder.CreateBr(mergeBlock);
        }

        currentFunction->insert(currentFunction->end(), mergeBlock);
        builder.SetInsertPoint(mergeBlock);
    }

    void generateMatch(const MatchStmt &stmt) {
        llvm::Value *subject = stmt.subject ? generateExpr(*stmt.subject) : nullptr;
        auto *endBlock = llvm::BasicBlock::Create(context, "match.end");
        llvm::BasicBlock *nextTestBlock = nullptr;

        for (size_t i = 0; i < stmt.cases.size(); ++i) {
            const auto &matchCase = stmt.cases[i];
            auto *caseBlock = llvm::BasicBlock::Create(context, "match.case", currentFunction);
            const bool isLast = i + 1 == stmt.cases.size();
            nextTestBlock = isLast ? endBlock : llvm::BasicBlock::Create(context, "match.next");

            if (!matchCase.condition) {
                builder.CreateBr(caseBlock);
            } else {
                llvm::Value *condition = nullptr;
                if (subject) {
                    condition = generateMatchEquality(subject, generateExpr(*matchCase.condition));
                } else {
                    condition = castValue(generateExpr(*matchCase.condition), llvm::Type::getInt1Ty(context));
                }
                builder.CreateCondBr(condition, caseBlock, nextTestBlock);
            }

            builder.SetInsertPoint(caseBlock);
            generateBlock(matchCase.body);
            if (!builder.GetInsertBlock()->getTerminator()) {
                builder.CreateBr(endBlock);
            }

            if (!isLast) {
                currentFunction->insert(currentFunction->end(), nextTestBlock);
                builder.SetInsertPoint(nextTestBlock);
            }
        }

        if (stmt.cases.empty()) {
            builder.CreateBr(endBlock);
        } else if (!builder.GetInsertBlock()->getTerminator() &&
                   builder.GetInsertBlock()->getParent() == currentFunction) {
            builder.CreateBr(endBlock);
        }
        currentFunction->insert(currentFunction->end(), endBlock);
        builder.SetInsertPoint(endBlock);
    }

    llvm::Value *generateMatchEquality(llvm::Value *lhs, llvm::Value *rhs) {
        if (lhs->getType()->isPointerTy() || rhs->getType()->isPointerTy()) {
            throw std::runtime_error("string/object match cases are not supported yet");
        }
        if (lhs->getType()->isIntegerTy(1) || rhs->getType()->isIntegerTy(1)) {
            return builder.CreateICmpEQ(castValue(lhs, llvm::Type::getInt1Ty(context)),
                                        castValue(rhs, llvm::Type::getInt1Ty(context)),
                                        "matcheq");
        }
        return builder.CreateICmpEQ(castValue(lhs, llvm::Type::getInt64Ty(context)),
                                    castValue(rhs, llvm::Type::getInt64Ty(context)),
                                    "matcheq");
    }

    void generateWhile(const WhileStmt &stmt) {
        auto *conditionBlock = llvm::BasicBlock::Create(context, "while.cond", currentFunction);
        auto *bodyBlock = llvm::BasicBlock::Create(context, "while.body");
        auto *endBlock = llvm::BasicBlock::Create(context, "while.end");
        builder.CreateBr(conditionBlock);

        builder.SetInsertPoint(conditionBlock);
        llvm::Value *condition = castValue(generateExpr(*stmt.condition), llvm::Type::getInt1Ty(context));
        builder.CreateCondBr(condition, bodyBlock, endBlock);

        currentFunction->insert(currentFunction->end(), bodyBlock);
        builder.SetInsertPoint(bodyBlock);
        generateBlock(stmt.body);
        if (!builder.GetInsertBlock()->getTerminator()) {
            builder.CreateBr(conditionBlock);
        }

        currentFunction->insert(currentFunction->end(), endBlock);
        builder.SetInsertPoint(endBlock);
    }

    llvm::Value *generateExpr(const Expr &expr) {
        if (const auto *integer = dynamic_cast<const IntExpr *>(&expr)) {
            return llvm::ConstantInt::get(llvm::Type::getInt64Ty(context), integer->value, true);
        }
        if (const auto *boolean = dynamic_cast<const BoolExpr *>(&expr)) {
            return llvm::ConstantInt::get(llvm::Type::getInt1Ty(context), boolean->value);
        }
        if (const auto *string = dynamic_cast<const StringExpr *>(&expr)) {
            return builder.CreateGlobalStringPtr(string->value, "str");
        }
        if (const auto *unary = dynamic_cast<const UnaryExpr *>(&expr)) {
            llvm::Value *operand = generateExpr(*unary->operand);
            if (unary->op == "-") {
                return builder.CreateNeg(castValue(operand, llvm::Type::getInt64Ty(context)), "negtmp");
            }
            if (unary->op == "!") {
                return builder.CreateNot(castValue(operand, llvm::Type::getInt1Ty(context)), "nottmp");
            }
            throw std::runtime_error("unsupported unary operator: " + unary->op);
        }
        if (const auto *binary = dynamic_cast<const BinaryExpr *>(&expr)) {
            return generateBinary(*binary);
        }
        if (const auto *name = dynamic_cast<const NameExpr *>(&expr)) {
            if (auto constant = findEnumConstant(name->name)) {
                return llvm::ConstantInt::get(llvm::Type::getInt64Ty(context), *constant, true);
            }
            Symbol symbol = lookup(name->name);
            if (symbol.arrayType) {
                return symbol.alloca;
            }
            return builder.CreateLoad(symbol.type, symbol.alloca, name->name);
        }
        if (const auto *call = dynamic_cast<const CallExpr *>(&expr)) {
            return generateCall(*call);
        }
        if (const auto *index = dynamic_cast<const IndexExpr *>(&expr)) {
            return generateIndex(*index);
        }
        if (const auto *array = dynamic_cast<const ArrayExpr *>(&expr)) {
            return generateArrayStorage(*array, "array.literal").first;
        }
        throw std::runtime_error("unsupported expression");
    }

    std::int64_t evalConstInt(const Expr &expr, std::int64_t iotaValue) {
        if (const auto *integer = dynamic_cast<const IntExpr *>(&expr)) {
            return integer->value;
        }
        if (const auto *name = dynamic_cast<const NameExpr *>(&expr)) {
            if (name->name == "iota") {
                return iotaValue;
            }
            if (auto constant = findEnumConstant(name->name)) {
                return *constant;
            }
            throw std::runtime_error("unknown constant name: " + name->name);
        }
        if (const auto *unary = dynamic_cast<const UnaryExpr *>(&expr)) {
            if (unary->op == "-") {
                return -evalConstInt(*unary->operand, iotaValue);
            }
            throw std::runtime_error("unsupported enum unary operator: " + unary->op);
        }
        if (const auto *binary = dynamic_cast<const BinaryExpr *>(&expr)) {
            const std::int64_t lhs = evalConstInt(*binary->lhs, iotaValue);
            const std::int64_t rhs = evalConstInt(*binary->rhs, iotaValue);
            if (binary->op == "+") {
                return lhs + rhs;
            }
            if (binary->op == "-") {
                return lhs - rhs;
            }
            if (binary->op == "*") {
                return lhs * rhs;
            }
            if (binary->op == "/") {
                return lhs / rhs;
            }
            if (binary->op == "%") {
                return lhs % rhs;
            }
        }
        throw std::runtime_error("unsupported enum constant expression");
    }

    llvm::Value *generateCall(const CallExpr &call) {
        const auto *callee = dynamic_cast<const NameExpr *>(call.callee.get());
        if (!callee) {
            if (const auto *functionExpr = dynamic_cast<const FunctionExpr *>(call.callee.get())) {
                llvm::Function *function = generateFunctionLiteral(*functionExpr);
                if (function->arg_size() != call.args.size()) {
                    throw std::runtime_error("wrong number of arguments for function literal");
                }
                std::vector<llvm::Value *> args;
                size_t index = 0;
                for (const auto &arg : call.args) {
                    llvm::Type *target = function->getArg(index++)->getType();
                    args.push_back(castValue(generateExpr(*arg), target));
                }
                return builder.CreateCall(function, args, "fn.literal.call");
            }
            throw std::runtime_error("only direct function calls are supported");
        }
        if (callee->name == "println") {
            return generatePrintln(call);
        }
        if (callee->name == "print") {
            return generatePrint(call, false);
        }
        if (callee->name == "fmt::Println" || callee->name == "io::Println") {
            return generatePrint(call, true);
        }
        if (callee->name == "fmt::Print" || callee->name == "io::Print") {
            return generatePrint(call, false);
        }
        if (callee->name == "os::Exit") {
            return generateExit(call);
        }
        if (callee->name == "len") {
            return generateLen(call);
        }
        if (callee->name == "strings::Len") {
            return generateStringLen(call);
        }
        llvm::Function *function = module.getFunction(callee->name);
        if (!function) {
            throw std::runtime_error("unknown function: " + callee->name);
        }
        if (function->arg_size() != call.args.size()) {
            throw std::runtime_error("wrong number of arguments for function: " + callee->name);
        }
        std::vector<llvm::Value *> args;
        size_t index = 0;
        for (const auto &arg : call.args) {
            llvm::Type *target = function->getArg(index++)->getType();
            args.push_back(castValue(generateExpr(*arg), target));
        }
        return builder.CreateCall(function, args, callee->name + ".call");
    }

    llvm::Function *generateFunctionLiteral(const FunctionExpr &expr) {
        std::vector<llvm::Type *> params;
        for (const auto &param : expr.params) {
            params.push_back(llvmType(param.type));
        }
        llvm::Type *retType = llvmType(expr.returnType);
        auto *type = llvm::FunctionType::get(retType, params, false);
        auto *function = llvm::Function::Create(
            type, llvm::Function::PrivateLinkage,
            "__jlc_fn_literal_" + std::to_string(nextFunctionLiteralId++), module);

        size_t index = 0;
        for (auto &arg : function->args()) {
            arg.setName(expr.params[index++].name);
        }

        llvm::Function *savedFunction = currentFunction;
        llvm::BasicBlock *savedBlock = builder.GetInsertBlock();
        auto savedScopes = std::move(scopes);

        currentFunction = function;
        scopes.clear();
        pushScope();
        auto *entry = llvm::BasicBlock::Create(context, "entry", currentFunction);
        builder.SetInsertPoint(entry);

        index = 0;
        for (auto &arg : currentFunction->args()) {
            auto *alloca = createEntryAlloca(arg.getType(), arg.getName().str());
            builder.CreateStore(&arg, alloca);
            scopes.back()[expr.params[index++].name] = {alloca, arg.getType()};
        }

        for (const auto &stmt : expr.body) {
            generateStmt(*stmt);
            if (builder.GetInsertBlock()->getTerminator()) {
                break;
            }
        }
        if (!builder.GetInsertBlock()->getTerminator()) {
            if (retType->isVoidTy()) {
                builder.CreateRetVoid();
            } else {
                builder.CreateRet(llvm::Constant::getNullValue(retType));
            }
        }

        currentFunction = savedFunction;
        scopes = std::move(savedScopes);
        builder.SetInsertPoint(savedBlock);
        return function;
    }

    llvm::Value *generateLen(const CallExpr &call) {
        if (call.args.size() != 1) {
            throw std::runtime_error("len expects exactly one argument");
        }
        const auto *name = dynamic_cast<const NameExpr *>(call.args.front().get());
        if (!name) {
            throw std::runtime_error("len currently expects an array variable");
        }
        Symbol symbol = lookup(name->name);
        if (!symbol.arrayType) {
            throw std::runtime_error("len currently supports arrays only");
        }
        return llvm::ConstantInt::get(llvm::Type::getInt64Ty(context), symbol.arrayLength);
    }

    llvm::Value *generateIndex(const IndexExpr &index) {
        const auto *name = dynamic_cast<const NameExpr *>(index.collection.get());
        if (!name) {
            throw std::runtime_error("indexing currently expects an array variable");
        }
        Symbol symbol = lookup(name->name);
        if (!symbol.arrayType) {
            throw std::runtime_error("indexing currently supports arrays only");
        }
        llvm::Value *offset = castValue(generateExpr(*index.index), llvm::Type::getInt64Ty(context));
        llvm::Value *elementPtr = builder.CreateInBoundsGEP(
            symbol.arrayType, symbol.alloca,
            {llvm::ConstantInt::get(llvm::Type::getInt64Ty(context), 0), offset},
            name->name + ".elem");
        return builder.CreateLoad(symbol.arrayType->getElementType(), elementPtr, name->name + ".load");
    }

    std::pair<llvm::AllocaInst *, llvm::ArrayType *>
    generateArrayStorage(const ArrayExpr &array, const std::string &name) {
        auto *elementType = llvm::Type::getInt64Ty(context);
        auto *arrayType = llvm::ArrayType::get(elementType, array.elements.size());
        auto *alloca = createEntryAlloca(arrayType, name);
        for (size_t i = 0; i < array.elements.size(); ++i) {
            llvm::Value *elementPtr = builder.CreateInBoundsGEP(
                arrayType, alloca,
                {llvm::ConstantInt::get(llvm::Type::getInt64Ty(context), 0),
                 llvm::ConstantInt::get(llvm::Type::getInt64Ty(context), i)},
                name + ".elem");
            builder.CreateStore(castValue(generateExpr(*array.elements[i]), elementType), elementPtr);
        }
        return {alloca, arrayType};
    }

    llvm::Value *generatePrintln(const CallExpr &call) {
        return generatePrint(call, true);
    }

    llvm::Value *generatePrint(const CallExpr &call, bool newline) {
        if (call.args.size() != 1) {
            throw std::runtime_error("print expects exactly one argument");
        }
        llvm::Value *value = generateExpr(*call.args.front());
        llvm::Value *format = nullptr;
        std::vector<llvm::Value *> args;
        if (value->getType()->isIntegerTy(1)) {
            format = builder.CreateGlobalStringPtr(newline ? "%ld\n" : "%ld", "fmt.bool");
            args.push_back(format);
            args.push_back(castValue(value, llvm::Type::getInt64Ty(context)));
        } else if (value->getType()->isIntegerTy()) {
            format = builder.CreateGlobalStringPtr(newline ? "%ld\n" : "%ld", "fmt.int");
            args.push_back(format);
            args.push_back(castValue(value, llvm::Type::getInt64Ty(context)));
        } else if (value->getType()->isPointerTy()) {
            format = builder.CreateGlobalStringPtr(newline ? "%s\n" : "%s", "fmt.str");
            args.push_back(format);
            args.push_back(value);
        } else {
            throw std::runtime_error("unsupported print argument");
        }
        return builder.CreateCall(printfFunction(), args, "print.call");
    }

    llvm::Value *generateExit(const CallExpr &call) {
        if (call.args.size() != 1) {
            throw std::runtime_error("os::Exit expects exactly one argument");
        }
        llvm::Value *code = castValue(generateExpr(*call.args.front()), llvm::Type::getInt32Ty(context));
        auto *type = llvm::FunctionType::get(llvm::Type::getVoidTy(context),
                                             {llvm::Type::getInt32Ty(context)}, false);
        auto callee = module.getOrInsertFunction("exit", type);
        auto *result = builder.CreateCall(callee, {code});
        builder.CreateUnreachable();
        return result;
    }

    llvm::Value *generateStringLen(const CallExpr &call) {
        if (call.args.size() != 1) {
            throw std::runtime_error("strings::Len expects exactly one argument");
        }
        llvm::Value *value = generateExpr(*call.args.front());
        if (!value->getType()->isPointerTy()) {
            throw std::runtime_error("strings::Len expects a string");
        }
        auto *type = llvm::FunctionType::get(llvm::Type::getInt64Ty(context),
                                             {llvm::PointerType::getUnqual(context)}, false);
        auto callee = module.getOrInsertFunction("strlen", type);
        return builder.CreateCall(callee, {value}, "strlen.call");
    }

    llvm::Value *generateBinary(const BinaryExpr &binary) {
        llvm::Value *lhs = generateExpr(*binary.lhs);
        llvm::Value *rhs = generateExpr(*binary.rhs);
        if (binary.op == "+") {
            return builder.CreateAdd(castValue(lhs, llvm::Type::getInt64Ty(context)),
                                     castValue(rhs, llvm::Type::getInt64Ty(context)), "addtmp");
        }
        if (binary.op == "-") {
            return builder.CreateSub(castValue(lhs, llvm::Type::getInt64Ty(context)),
                                     castValue(rhs, llvm::Type::getInt64Ty(context)), "subtmp");
        }
        if (binary.op == "*") {
            return builder.CreateMul(castValue(lhs, llvm::Type::getInt64Ty(context)),
                                     castValue(rhs, llvm::Type::getInt64Ty(context)), "multmp");
        }
        if (binary.op == "/") {
            return builder.CreateSDiv(castValue(lhs, llvm::Type::getInt64Ty(context)),
                                      castValue(rhs, llvm::Type::getInt64Ty(context)), "divtmp");
        }
        if (binary.op == "%") {
            return builder.CreateSRem(castValue(lhs, llvm::Type::getInt64Ty(context)),
                                      castValue(rhs, llvm::Type::getInt64Ty(context)), "remtmp");
        }
        if (binary.op == "&&") {
            return builder.CreateAnd(castValue(lhs, llvm::Type::getInt1Ty(context)),
                                     castValue(rhs, llvm::Type::getInt1Ty(context)), "andtmp");
        }
        if (binary.op == "||") {
            return builder.CreateOr(castValue(lhs, llvm::Type::getInt1Ty(context)),
                                    castValue(rhs, llvm::Type::getInt1Ty(context)), "ortmp");
        }
        return generateComparison(binary.op, lhs, rhs);
    }

    llvm::Value *generateComparison(const std::string &op, llvm::Value *lhs, llvm::Value *rhs) {
        lhs = castValue(lhs, llvm::Type::getInt64Ty(context));
        rhs = castValue(rhs, llvm::Type::getInt64Ty(context));
        if (op == "==") {
            return builder.CreateICmpEQ(lhs, rhs, "eqtmp");
        }
        if (op == "!=") {
            return builder.CreateICmpNE(lhs, rhs, "netmp");
        }
        if (op == "<") {
            return builder.CreateICmpSLT(lhs, rhs, "lttmp");
        }
        if (op == "<=") {
            return builder.CreateICmpSLE(lhs, rhs, "letmp");
        }
        if (op == ">") {
            return builder.CreateICmpSGT(lhs, rhs, "gttmp");
        }
        if (op == ">=") {
            return builder.CreateICmpSGE(lhs, rhs, "getmp");
        }
        throw std::runtime_error("unsupported binary operator: " + op);
    }

    llvm::Value *castValue(llvm::Value *value, llvm::Type *target) {
        if (value->getType() == target) {
            return value;
        }
        if (value->getType()->isIntegerTy(1) && target->isIntegerTy(64)) {
            return builder.CreateZExt(value, target, "booltoint");
        }
        if (value->getType()->isIntegerTy(64) && target->isIntegerTy(1)) {
            return builder.CreateICmpNE(value, llvm::ConstantInt::get(value->getType(), 0), "inttobool");
        }
        if (value->getType()->isIntegerTy(64) && target->isIntegerTy(32)) {
            return builder.CreateTrunc(value, target, "trunctmp");
        }
        if (value->getType()->isIntegerTy(32) && target->isIntegerTy(64)) {
            return builder.CreateSExt(value, target, "sexttmp");
        }
        if (value->getType()->isPointerTy() && target->isPointerTy()) {
            return value;
        }
        throw std::runtime_error("cannot cast LLVM value");
    }

    llvm::FunctionCallee printfFunction() {
        auto *type = llvm::FunctionType::get(
            llvm::Type::getInt32Ty(context),
            {llvm::PointerType::getUnqual(context)}, true);
        return module.getOrInsertFunction("printf", type);
    }

    llvm::AllocaInst *createEntryAlloca(llvm::Type *type, const std::string &name) {
        llvm::IRBuilder<> entryBuilder(&currentFunction->getEntryBlock(),
                                       currentFunction->getEntryBlock().begin());
        return entryBuilder.CreateAlloca(type, nullptr, name);
    }

    Symbol lookup(const std::string &name) {
        for (auto scope = scopes.rbegin(); scope != scopes.rend(); ++scope) {
            auto it = scope->find(name);
            if (it != scope->end()) {
                return it->second;
            }
        }
        throw std::runtime_error("unknown name: " + name);
    }

    std::optional<std::int64_t> findEnumConstant(const std::string &name) const {
        auto it = enumConstants.find(name);
        if (it == enumConstants.end()) {
            return std::nullopt;
        }
        return it->second;
    }

    void pushScope() { scopes.emplace_back(); }
    void popScope() { scopes.pop_back(); }

    llvm::LLVMContext context;
    llvm::Module module;
    llvm::IRBuilder<> builder;
    llvm::Function *currentFunction = nullptr;
    std::vector<std::unordered_map<std::string, Symbol>> scopes;
    std::unordered_map<std::string, std::int64_t> enumConstants;
    size_t nextFunctionLiteralId = 0;
};

} // namespace

void emitLLVM(const Program &program, std::ostream &out,
              const std::filesystem::path &sourceName) {
    Codegen codegen(sourceName);
    codegen.generate(program);
    codegen.print(out);
}

} // namespace jlc
