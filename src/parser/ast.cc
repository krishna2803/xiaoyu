// out of line special members so the recursive ast types compile

#include "parser/ast.hh"

namespace xiaoyu {

Expr::Expr() : data(Expr::Literal{}) {}
Expr::Expr(Expr &&) noexcept = default;
Expr &Expr::operator=(Expr &&) noexcept = default;
Expr::~Expr() = default;

Stmt::Stmt() : data(Stmt::Break{}) {}
Stmt::Stmt(Stmt &&) noexcept = default;
Stmt &Stmt::operator=(Stmt &&) noexcept = default;
Stmt::~Stmt() = default;

} // namespace xiaoyu
