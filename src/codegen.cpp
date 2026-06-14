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
#include <unordered_map>

namespace jlc {
namespace {

class Codegen final {
public:
    explicit Codegen(const std::filesystem::path &sourceName)
        : module(sourceName.string(), context), builder(context) {
        module.setTargetTriple(llvm::sys::getDefaultTargetTriple());
    }

    void generate(const Program &program) {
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

    void generateFunction(const FunctionDecl &function) {
        currentFunction = module.getFunction(function.name);
        if (!currentFunction) {
            throw std::runtime_error("internal error: missing function " + function.name);
        }
        auto *entry = llvm::BasicBlock::Create(context, "entry", currentFunction);
        builder.SetInsertPoint(entry);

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
    }

    void generateStmt(const Stmt &stmt) {
        if (const auto *ret = dynamic_cast<const ReturnStmt *>(&stmt)) {
            if (ret->value) {
                builder.CreateRet(castValue(generateExpr(*ret->value), currentFunction->getReturnType()));
            } else {
                builder.CreateRetVoid();
            }
            return;
        }
        if (const auto *expr = dynamic_cast<const ExprStmt *>(&stmt)) {
            (void)generateExpr(*expr->expr);
            return;
        }
        if (dynamic_cast<const VarDeclStmt *>(&stmt)) {
            throw std::runtime_error("variable declarations are not supported in this stage");
        }
        throw std::runtime_error("unsupported statement");
    }

    llvm::Value *generateExpr(const Expr &expr) {
        if (const auto *integer = dynamic_cast<const IntExpr *>(&expr)) {
            return llvm::ConstantInt::get(llvm::Type::getInt64Ty(context), integer->value, true);
        }
        if (const auto *boolean = dynamic_cast<const BoolExpr *>(&expr)) {
            return llvm::ConstantInt::get(llvm::Type::getInt1Ty(context), boolean->value);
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
            throw std::runtime_error("unknown name in this stage: " + name->name);
        }
        if (dynamic_cast<const StringExpr *>(&expr) || dynamic_cast<const CallExpr *>(&expr)) {
            throw std::runtime_error("strings and calls are not supported in this stage");
        }
        throw std::runtime_error("unsupported expression");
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
        throw std::runtime_error("cannot cast LLVM value");
    }

    llvm::LLVMContext context;
    llvm::Module module;
    llvm::IRBuilder<> builder;
    llvm::Function *currentFunction = nullptr;
};

} // namespace

void emitLLVM(const Program &program, std::ostream &out,
              const std::filesystem::path &sourceName) {
    Codegen codegen(sourceName);
    codegen.generate(program);
    codegen.print(out);
}

} // namespace jlc
