#pragma once

#include <cstdint>
#include <memory>
#include <ostream>
#include <string>
#include <utility>
#include <vector>

namespace jlc {

enum class TypeKind { Void, Int, Bool, String, User };

struct Type {
    TypeKind kind = TypeKind::Void;
    std::string name;
};

struct Parameter {
    std::string name;
    Type type;
};

struct Expr {
    virtual ~Expr() = default;
    virtual void dump(std::ostream &out, int indent) const = 0;
};

using ExprPtr = std::shared_ptr<Expr>;

struct IntExpr final : Expr {
    explicit IntExpr(std::int64_t value) : value(value) {}
    std::int64_t value;
    void dump(std::ostream &out, int indent) const override;
};

struct BoolExpr final : Expr {
    explicit BoolExpr(bool value) : value(value) {}
    bool value;
    void dump(std::ostream &out, int indent) const override;
};

struct StringExpr final : Expr {
    explicit StringExpr(std::string value) : value(std::move(value)) {}
    std::string value;
    void dump(std::ostream &out, int indent) const override;
};

struct NameExpr final : Expr {
    explicit NameExpr(std::string name) : name(std::move(name)) {}
    std::string name;
    void dump(std::ostream &out, int indent) const override;
};

struct UnaryExpr final : Expr {
    UnaryExpr(std::string op, ExprPtr operand)
        : op(std::move(op)), operand(std::move(operand)) {}
    std::string op;
    ExprPtr operand;
    void dump(std::ostream &out, int indent) const override;
};

struct BinaryExpr final : Expr {
    BinaryExpr(std::string op, ExprPtr lhs, ExprPtr rhs)
        : op(std::move(op)), lhs(std::move(lhs)), rhs(std::move(rhs)) {}
    std::string op;
    ExprPtr lhs;
    ExprPtr rhs;
    void dump(std::ostream &out, int indent) const override;
};

struct CallExpr final : Expr {
    CallExpr(ExprPtr callee, std::vector<ExprPtr> args)
        : callee(std::move(callee)), args(std::move(args)) {}
    ExprPtr callee;
    std::vector<ExprPtr> args;
    void dump(std::ostream &out, int indent) const override;
};

struct IndexExpr final : Expr {
    IndexExpr(ExprPtr collection, ExprPtr index)
        : collection(std::move(collection)), index(std::move(index)) {}
    ExprPtr collection;
    ExprPtr index;
    void dump(std::ostream &out, int indent) const override;
};

struct ArrayExpr final : Expr {
    explicit ArrayExpr(std::vector<ExprPtr> elements) : elements(std::move(elements)) {}
    std::vector<ExprPtr> elements;
    void dump(std::ostream &out, int indent) const override;
};

struct Stmt {
    virtual ~Stmt() = default;
    virtual void dump(std::ostream &out, int indent) const = 0;
};

using StmtPtr = std::shared_ptr<Stmt>;

struct FunctionExpr final : Expr {
    FunctionExpr(std::vector<Parameter> params, Type returnType, std::vector<StmtPtr> body)
        : params(std::move(params)), returnType(std::move(returnType)), body(std::move(body)) {}
    std::vector<Parameter> params;
    Type returnType;
    std::vector<StmtPtr> body;
    void dump(std::ostream &out, int indent) const override;
};

struct VarDeclStmt final : Stmt {
    VarDeclStmt(bool isMutable, std::string name, Type type, ExprPtr init)
        : isMutable(isMutable), name(std::move(name)), type(std::move(type)),
          init(std::move(init)) {}
    bool isMutable;
    std::string name;
    Type type;
    ExprPtr init;
    void dump(std::ostream &out, int indent) const override;
};

struct AssignStmt final : Stmt {
    AssignStmt(std::string name, ExprPtr value)
        : name(std::move(name)), value(std::move(value)) {}
    std::string name;
    ExprPtr value;
    void dump(std::ostream &out, int indent) const override;
};

struct ReturnStmt final : Stmt {
    explicit ReturnStmt(ExprPtr value) : value(std::move(value)) {}
    ExprPtr value;
    void dump(std::ostream &out, int indent) const override;
};

struct IfStmt final : Stmt {
    IfStmt(ExprPtr condition, std::vector<StmtPtr> thenBody, std::vector<StmtPtr> elseBody)
        : condition(std::move(condition)), thenBody(std::move(thenBody)),
          elseBody(std::move(elseBody)) {}
    ExprPtr condition;
    std::vector<StmtPtr> thenBody;
    std::vector<StmtPtr> elseBody;
    void dump(std::ostream &out, int indent) const override;
};

struct MatchCase {
    ExprPtr condition;
    std::vector<StmtPtr> body;
};

struct MatchStmt final : Stmt {
    MatchStmt(ExprPtr subject, std::vector<MatchCase> cases)
        : subject(std::move(subject)), cases(std::move(cases)) {}
    ExprPtr subject;
    std::vector<MatchCase> cases;
    void dump(std::ostream &out, int indent) const override;
};

struct WhileStmt final : Stmt {
    WhileStmt(ExprPtr condition, std::vector<StmtPtr> body)
        : condition(std::move(condition)), body(std::move(body)) {}
    ExprPtr condition;
    std::vector<StmtPtr> body;
    void dump(std::ostream &out, int indent) const override;
};

struct BlockStmt final : Stmt {
    explicit BlockStmt(std::vector<StmtPtr> body) : body(std::move(body)) {}
    std::vector<StmtPtr> body;
    void dump(std::ostream &out, int indent) const override;
};

struct ExprStmt final : Stmt {
    explicit ExprStmt(ExprPtr expr) : expr(std::move(expr)) {}
    ExprPtr expr;
    void dump(std::ostream &out, int indent) const override;
};

struct FunctionDecl {
    std::string name;
    std::vector<Parameter> params;
    Type returnType;
    std::vector<StmtPtr> body;
    void dump(std::ostream &out, int indent) const;
};

struct FieldDecl {
    std::string name;
    Type type;
};

struct StructDecl {
    std::string name;
    std::vector<FieldDecl> fields;
    void dump(std::ostream &out, int indent) const;
};

struct ImplDecl {
    Type traitType;
    Type targetType;
    std::vector<FunctionDecl> methods;
    void dump(std::ostream &out, int indent) const;
};

struct EnumMember {
    std::string name;
    ExprPtr value;
};

struct EnumDecl {
    std::string name;
    Type backingType;
    std::vector<EnumMember> members;
    void dump(std::ostream &out, int indent) const;
};

struct TraitDecl {
    std::string name;
    std::vector<Type> inherits;
    std::vector<FunctionDecl> methods;
    void dump(std::ostream &out, int indent) const;
};

struct TypeDecl {
    std::string name;
    Type target;
    void dump(std::ostream &out, int indent) const;
};

struct Program {
    std::vector<std::string> uses;
    std::vector<StructDecl> structs;
    std::vector<EnumDecl> enums;
    std::vector<TraitDecl> traits;
    std::vector<TypeDecl> types;
    std::vector<ImplDecl> impls;
    std::vector<FunctionDecl> functions;
    void dump(std::ostream &out) const;
};

void mergeProgram(Program &target, Program source);
Type typeFromName(const std::string &name);
std::string toString(Type type);

} // namespace jlc
