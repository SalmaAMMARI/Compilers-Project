#ifndef TAINTLANG_INTERP_H
#define TAINTLANG_INTERP_H

#include "ir.h"
#include "symtab.h"
#include <stdio.h>

int ir_interpret(const IRProgram *ir, const SemanticContext *sem, FILE *in, FILE *out);

#endif
