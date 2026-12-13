#ifndef TAINTLANG_IR_H
#define TAINTLANG_IR_H

#include "ast.h"
#include "symtab.h"
#include <stdio.h>

typedef enum IROp {
    IR_COPY,
    IR_NEG,
    IR_NOT,
    IR_ADD, IR_SUB, IR_MUL, IR_DIV,
    IR_EQ, IR_NE, IR_LT, IR_LE, IR_GT, IR_GE,
    IR_AND, IR_OR,
    IR_PRINT,
    IR_CALL_INPUT,
    IR_CALL_SANITIZE,
    IR_CALL_SINK,
    IR_LABEL,
    IR_JUMP,
    IR_BRANCH_FALSE,
    IR_PC_PUSH,
    IR_PC_POP
} IROp;

typedef enum OperandKind {
    OPERAND_NONE,
    OPERAND_CONST,
    OPERAND_TEMP,
    OPERAND_SYMBOL
} OperandKind;

typedef struct Operand {
    OperandKind kind;
    long value;
    unsigned id;
} Operand;

typedef struct IRInstr {
    int index;              /* 0-based index assigned when building array/CFG */
    IROp op;
    Operand result;
    Operand left;
    Operand right;
    unsigned label;
    const char *callee;     /* builtin name for call instructions */
    unsigned taint_mask;    /* source/sanitizer/sink taint bitmask */
    SourcePos pos;
    struct IRInstr *next;
} IRInstr;

typedef struct IRProgram {
    IRInstr *head;
    IRInstr *tail;
    unsigned next_temp;
    unsigned next_label;
    int instr_count;
} IRProgram;

Operand ir_const(long value);
Operand ir_fresh_temp(IRProgram *ir);
unsigned ir_fresh_label(IRProgram *ir);

void ir_emit_copy(IRProgram *ir, Operand dst, Operand src, SourcePos pos);
void ir_emit_unary(IRProgram *ir, IROp op, Operand dst, Operand src, SourcePos pos);
void ir_emit_binary(IRProgram *ir, IROp op, Operand dst, Operand left, Operand right, SourcePos pos);
void ir_emit_print(IRProgram *ir, Operand value, SourcePos pos);
void ir_emit_call_input(IRProgram *ir, Operand dst, const char *name, unsigned taint_mask, SourcePos pos);
void ir_emit_call_sanitize(IRProgram *ir, Operand dst, Operand arg, const char *name, unsigned taint_mask, SourcePos pos);
void ir_emit_call_sink(IRProgram *ir, Operand arg, const char *name, unsigned taint_mask, SourcePos pos);
void ir_emit_label(IRProgram *ir, unsigned label, SourcePos pos);
void ir_emit_jump(IRProgram *ir, unsigned label, SourcePos pos);
void ir_emit_branch_false(IRProgram *ir, Operand cond, unsigned label, SourcePos pos);
void ir_emit_pc_push(IRProgram *ir, Operand cond, SourcePos pos);
void ir_emit_pc_pop(IRProgram *ir, SourcePos pos);

void ir_free(IRProgram *ir);
int ir_verify(const IRProgram *ir);
void ir_format_operand(Operand op, const SemanticContext *sem, char *buf, size_t buf_size);
void ir_format_instr(const IRInstr *instr, const SemanticContext *sem, char *buf, size_t buf_size);
void ir_dump(const IRProgram *ir, const SemanticContext *sem, FILE *out);

const char *ir_op_name(IROp op);

#endif
