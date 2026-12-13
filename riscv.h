#ifndef TAINTLANG_RISCV_H
#define TAINTLANG_RISCV_H

#include "ir.h"
#include "symtab.h"
#include <stdio.h>

/* Simple stack-based RV32IM generator compatible with RARS */
void riscv_emit(const IRProgram *ir, const SemanticContext *sem, FILE *out);

#endif
