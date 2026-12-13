#ifndef TAINTLANG_CFG_H
#define TAINTLANG_CFG_H

#include "ir.h"
#include "symtab.h"
#include <stdio.h>

typedef struct BasicBlock {
    int id;             /* 1-based block id (B1, B2, ...) */
    int first;          /* inclusive index into cfg->instrs */
    int last;           /* inclusive index into cfg->instrs */

    int *succs;
    int succ_count;
    int *preds;
    int pred_count;
} BasicBlock;

typedef struct CFG {
    IRInstr **instrs;
    int instr_count;

    BasicBlock *blocks;
    int block_count;
} CFG;

void cfg_build(CFG *cfg, const IRProgram *ir);
void cfg_free(CFG *cfg);
void cfg_dump(const CFG *cfg, const SemanticContext *sem, FILE *out);

#endif
