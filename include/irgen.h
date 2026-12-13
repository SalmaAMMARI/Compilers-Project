#ifndef TAINTLANG_IRGEN_H
#define TAINTLANG_IRGEN_H

#include "ast.h"
#include "ir.h"

int ir_generate(const Ast *program, int semantic_errors, IRProgram *ir);

#endif
