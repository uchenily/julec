#include "jlc/ast.hpp"

#include <stdexcept>

namespace jlc {
namespace {

void writeIndent(std::ostream &out, int indent) {
    for (int i = 0; i < indent; ++i) {
        out << ' ';
    }
}

void writeLine(std::ostream &out, int indent, const std::string &text) {
    writeIndent(out, indent);
    out << text << '\n';
}

} // namespace

Type typeFromName(const std::string &name) {
    if (name.empty() || name == "void") {
        return {TypeKind::Void, "void"};
    }
    if (name == "int" || name == "i64") {
        return {TypeKind::Int, name};
    }
    if (name == "i32") {
        return {TypeKind::Int, name};
    }
    if (name == "bool") {
        return {TypeKind::Bool, name};
    }
    if (name == "string") {
        return {TypeKind::String, name};
    }
    return {TypeKind::User, name};
}

std::string toString(Type type) {
    return type.name.empty() ? "void" : type.name;
}

void IntExpr::dump(std::ostream &out, int indent) const {
    writeLine(out, indent, "Int(" + std::to_string(value) + ")");
}

void BoolExpr::dump(std::ostream &out, int indent) const {
    writeLine(out, indent, std::string("Bool(") + (value ? "true" : "false") + ")");
}

void StringExpr::dump(std::ostream &out, int indent) const {
    writeLine(out, indent, "String(\"" + value + "\")");
}

void NameExpr::dump(std::ostream &out, int indent) const {
    writeLine(out, indent, "Name(" + name + ")");
}

void UnaryExpr::dump(std::ostream &out, int indent) const {
    writeLine(out, indent, "Unary(" + op + ")");
    operand->dump(out, indent + 2);
}

void BinaryExpr::dump(std::ostream &out, int indent) const {
    writeLine(out, indent, "Binary(" + op + ")");
    lhs->dump(out, indent + 2);
    rhs->dump(out, indent + 2);
}

void CallExpr::dump(std::ostream &out, int indent) const {
    writeLine(out, indent, "Call");
    callee->dump(out, indent + 2);
    for (const auto &arg : args) {
        arg->dump(out, indent + 2);
    }
}

void IndexExpr::dump(std::ostream &out, int indent) const {
    writeLine(out, indent, "Index");
    collection->dump(out, indent + 2);
    index->dump(out, indent + 2);
}

void ArrayExpr::dump(std::ostream &out, int indent) const {
    writeLine(out, indent, "Array");
    for (const auto &element : elements) {
        element->dump(out, indent + 2);
    }
}

void FunctionExpr::dump(std::ostream &out, int indent) const {
    writeLine(out, indent, "FunctionLiteral(" + toString(returnType) + ")");
    for (const auto &param : params) {
        writeLine(out, indent + 2, "Param(" + param.name + ": " + toString(param.type) + ")");
    }
    for (const auto &stmt : body) {
        stmt->dump(out, indent + 2);
    }
}

void VarDeclStmt::dump(std::ostream &out, int indent) const {
    writeLine(out, indent, std::string(isMutable ? "MutDecl(" : "LetDecl(") + name + ": " + toString(type) + ")");
    init->dump(out, indent + 2);
}

void AssignStmt::dump(std::ostream &out, int indent) const {
    writeLine(out, indent, "Assign(" + name + ")");
    value->dump(out, indent + 2);
}

void ReturnStmt::dump(std::ostream &out, int indent) const {
    writeLine(out, indent, "Return");
    if (value) {
        value->dump(out, indent + 2);
    }
}

void IfStmt::dump(std::ostream &out, int indent) const {
    writeLine(out, indent, "If");
    condition->dump(out, indent + 2);
    writeLine(out, indent + 2, "Then");
    for (const auto &stmt : thenBody) {
        stmt->dump(out, indent + 4);
    }
    if (!elseBody.empty()) {
        writeLine(out, indent + 2, "Else");
        for (const auto &stmt : elseBody) {
            stmt->dump(out, indent + 4);
        }
    }
}

void MatchStmt::dump(std::ostream &out, int indent) const {
    writeLine(out, indent, "Match");
    if (subject) {
        writeLine(out, indent + 2, "Subject");
        subject->dump(out, indent + 4);
    }
    for (const auto &matchCase : cases) {
        writeLine(out, indent + 2, matchCase.condition ? "Case" : "Default");
        if (matchCase.condition) {
            matchCase.condition->dump(out, indent + 4);
        }
        for (const auto &stmt : matchCase.body) {
            stmt->dump(out, indent + 4);
        }
    }
}

void WhileStmt::dump(std::ostream &out, int indent) const {
    writeLine(out, indent, "While");
    condition->dump(out, indent + 2);
    for (const auto &stmt : body) {
        stmt->dump(out, indent + 2);
    }
}

void BlockStmt::dump(std::ostream &out, int indent) const {
    writeLine(out, indent, "Block");
    for (const auto &stmt : body) {
        stmt->dump(out, indent + 2);
    }
}

void ExprStmt::dump(std::ostream &out, int indent) const {
    writeLine(out, indent, "ExprStmt");
    expr->dump(out, indent + 2);
}

void FunctionDecl::dump(std::ostream &out, int indent) const {
    writeLine(out, indent, "Function(" + name + " -> " + toString(returnType) + ")");
    for (const auto &param : params) {
        writeLine(out, indent + 2, "Param(" + param.name + ": " + toString(param.type) + ")");
    }
    for (const auto &stmt : body) {
        stmt->dump(out, indent + 2);
    }
}

void StructDecl::dump(std::ostream &out, int indent) const {
    writeLine(out, indent, "Struct(" + name + ")");
    for (const auto &field : fields) {
        writeLine(out, indent + 2, "Field(" + field.name + ": " + toString(field.type) + ")");
    }
}

void ImplDecl::dump(std::ostream &out, int indent) const {
    if (targetType.kind == TypeKind::Void) {
        writeLine(out, indent, "Impl(" + toString(traitType) + ")");
    } else {
        writeLine(out, indent, "Impl(" + toString(traitType) + " for " + toString(targetType) + ")");
    }
    for (const auto &method : methods) {
        method.dump(out, indent + 2);
    }
}

void EnumDecl::dump(std::ostream &out, int indent) const {
    writeLine(out, indent, "Enum(" + name + ": " + toString(backingType) + ")");
    for (const auto &member : members) {
        writeLine(out, indent + 2, "Member(" + member.name + ")");
        if (member.value) {
            member.value->dump(out, indent + 4);
        }
    }
}

void TraitDecl::dump(std::ostream &out, int indent) const {
    writeLine(out, indent, "Trait(" + name + ")");
    for (const auto &inherit : inherits) {
        writeLine(out, indent + 2, "Inherit(" + toString(inherit) + ")");
    }
    for (const auto &method : methods) {
        method.dump(out, indent + 2);
    }
}

void TypeDecl::dump(std::ostream &out, int indent) const {
    writeLine(out, indent, "Type(" + name + ": " + toString(target) + ")");
}

void Program::dump(std::ostream &out) const {
    writeLine(out, 0, "Program");
    for (const auto &use : uses) {
        writeLine(out, 2, "Use(\"" + use + "\")");
    }
    for (const auto &structDecl : structs) {
        structDecl.dump(out, 2);
    }
    for (const auto &enumDecl : enums) {
        enumDecl.dump(out, 2);
    }
    for (const auto &traitDecl : traits) {
        traitDecl.dump(out, 2);
    }
    for (const auto &typeDecl : types) {
        typeDecl.dump(out, 2);
    }
    for (const auto &impl : impls) {
        impl.dump(out, 2);
    }
    for (const auto &function : functions) {
        function.dump(out, 2);
    }
}

void mergeProgram(Program &target, Program source) {
    target.uses.insert(target.uses.end(), source.uses.begin(), source.uses.end());
    target.structs.insert(target.structs.end(), source.structs.begin(), source.structs.end());
    target.enums.insert(target.enums.end(), source.enums.begin(), source.enums.end());
    target.traits.insert(target.traits.end(), source.traits.begin(), source.traits.end());
    target.types.insert(target.types.end(), source.types.begin(), source.types.end());
    target.impls.insert(target.impls.end(), source.impls.begin(), source.impls.end());
    target.functions.insert(target.functions.end(), source.functions.begin(), source.functions.end());
}

} // namespace jlc
