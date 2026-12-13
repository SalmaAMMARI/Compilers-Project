#ifndef TAINTLANG_SEMA_H
#define TAINTLANG_SEMA_H

#include "ast.h"
#include "symtab.h"

int semantic_check_program(SemanticContext *ctx, Ast *program);

#endif
