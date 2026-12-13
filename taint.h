#ifndef TAINTLANG_TAINT_H
#define TAINTLANG_TAINT_H

#include "cfg.h"
#include "ir.h"
#include "symtab.h"
#include <stdio.h>

typedef struct TaintStep {
    int instr_index;
    SourcePos pos;
    char text[256];
    char note[96];
} TaintStep;

typedef struct TaintViolation {
    const char *sink_name;
    SourcePos pos;
    int sink_instr_index;
    unsigned leaked_mask;
    TaintStep *steps;
    int step_count;
} TaintViolation;

typedef struct TaintWarning {
    const char *sanitizer_name;
    SourcePos pos;
    int instr_index;
    unsigned checked_mask;
    char message[256];
} TaintWarning;

typedef struct TaintResult {
    int block_count;
    int num_symbols;
    int num_temps;
    int slot_count;

    unsigned **in_mask;   /* [block_count][slot_count] */
    unsigned **out_mask;  /* [block_count][slot_count] */
    int iterations;

    TaintViolation *violations;
    int violation_count;

    TaintWarning *warnings;
    int warning_count;
} TaintResult;

void taint_format_mask(unsigned mask, char *buf, size_t buf_size);
int taint_analyze(const CFG *cfg, const IRProgram *ir, const SemanticContext *sem, TaintResult *res);
void taint_free(TaintResult *res);
void taint_print_report(const TaintResult *res, FILE *out);
void taint_dump_json(const CFG *cfg, const IRProgram *ir, const SemanticContext *sem,
                     const TaintResult *res, const char *filename, FILE *out);

#endif
