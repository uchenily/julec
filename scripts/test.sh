#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
OUT="${ROOT}/tests/out"
mkdir -p "${OUT}"

"${ROOT}/scripts/build.sh" >/dev/null

"${ROOT}/scripts/jlc.sh" --emit-llvm "${ROOT}/tests/compile/return_expr.jule" > "${OUT}/return_expr.ll"
grep -q "define i64 @main" "${OUT}/return_expr.ll"
"${ROOT}/scripts/jlc.sh" --emit-ast "${ROOT}/tests/parse/use_decl.jule" > "${OUT}/use_decl.ast"
grep -q 'Use("std/fmt")' "${OUT}/use_decl.ast"
"${ROOT}/scripts/jlc.sh" --emit-ast "${ROOT}/tests/parse/struct_impl.jule" > "${OUT}/struct_impl.ast"
grep -q 'Struct(Point)' "${OUT}/struct_impl.ast"
grep -q 'Impl(Shape for Point)' "${OUT}/struct_impl.ast"
"${ROOT}/scripts/jlc.sh" --emit-ast "${ROOT}/tests/parse/traits.jule" > "${OUT}/traits.ast"
grep -q 'Trait(Shape)' "${OUT}/traits.ast"
grep -q 'Inherit(Shape)' "${OUT}/traits.ast"
grep -q 'Type(Alias: Shape)' "${OUT}/traits.ast"

"${ROOT}/scripts/compile.sh" "${ROOT}/tests/compile/return_expr.jule" "${OUT}/return_expr"
set +e
"${OUT}/return_expr"
code=$?
set -e
[[ "${code}" -eq 42 ]]

"${ROOT}/scripts/compile.sh" "${ROOT}/tests/compile/control_flow.jule" "${OUT}/control_flow"
set +e
"${OUT}/control_flow"
code=$?
set -e
[[ "${code}" -eq 9 ]]

"${ROOT}/scripts/compile.sh" "${ROOT}/tests/compile/match.jule" "${OUT}/match"
set +e
"${OUT}/match"
code=$?
set -e
[[ "${code}" -eq 42 ]]

"${ROOT}/scripts/compile.sh" "${ROOT}/tests/compile/arrays.jule" "${OUT}/arrays"
set +e
"${OUT}/arrays"
code=$?
set -e
[[ "${code}" -eq 42 ]]

"${ROOT}/scripts/compile.sh" "${ROOT}/tests/compile/enum.jule" "${OUT}/enum"
set +e
"${OUT}/enum"
code=$?
set -e
[[ "${code}" -eq 33 ]]

"${ROOT}/scripts/compile.sh" "${ROOT}/tests/compile/function_literal.jule" "${OUT}/function_literal"
set +e
"${OUT}/function_literal"
code=$?
set -e
[[ "${code}" -eq 42 ]]

"${ROOT}/scripts/compile.sh" "${ROOT}/tests/compile/std_modules.jule" "${OUT}/std_modules"
set +e
"${OUT}/std_modules" > "${OUT}/std_modules.stdout"
code=$?
set -e
[[ "${code}" -eq 42 ]]
diff -u <(printf "len=5\nnative\n") "${OUT}/std_modules.stdout"

"${ROOT}/scripts/compile.sh" "${ROOT}/tests/package/simple" "${OUT}/package_simple"
set +e
"${OUT}/package_simple" > "${OUT}/package_simple.stdout"
code=$?
set -e
[[ "${code}" -eq 42 ]]
diff -u <(printf "42\n") "${OUT}/package_simple.stdout"

"${ROOT}/scripts/compile.sh" "${ROOT}/tests/compile/functions_println.jule" "${OUT}/functions_println"
"${OUT}/functions_println" > "${OUT}/functions_println.stdout"
diff -u <(printf "answer\n42\n") "${OUT}/functions_println.stdout"

echo "all Jule compile tests passed"
