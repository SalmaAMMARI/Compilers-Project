#include "ir.h"

#include <assert.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

static void append_instr(IRProgram *ir, IRInstr *instr)
{
    assert(instr != NULL && instr->next == NULL);
    instr->index = ir->instr_count++;
    if (ir->tail == NULL) {
        ir->head = instr;
    } else {
        ir->tail->next = instr;
    }
    ir->tail = instr;
}

static IRInstr *new_instr(IRProgram *ir, IROp op, SourcePos pos)
{
    IRInstr *instr = (IRInstr *)calloc(1, sizeof(IRInstr));
    if (instr == NULL) {
        fprintf(stderr, "fatal: out of memory allocating IR instruction\n");
        exit(EXIT_FAILURE);
    }
    instr->op = op;
    instr->pos = pos;
    append_instr(ir, instr);
    return instr;
}

Operand ir_const(long value)
{
    Operand op = {0};
    op.kind = OPERAND_CONST;
    op.value = value;
    return op;
}

Operand ir_fresh_temp(IRProgram *ir)
{
    assert(ir->next_temp > 0 && ir->next_temp < UINT_MAX);
    Operand op = {0};
    op.kind = OPERAND_TEMP;
    op.id = ir->next_temp++;
    return op;
}

unsigned ir_fresh_label(IRProgram *ir)
{
    assert(ir->next_label > 0 && ir->next_label < UINT_MAX);
    return ir->next_label++;
}

void ir_emit_copy(IRProgram *ir, Operand dst, Operand src, SourcePos pos)
{
    assert(dst.kind == OPERAND_SYMBOL || dst.kind == OPERAND_TEMP);
    assert(src.kind != OPERAND_NONE);
    IRInstr *i = new_instr(ir, IR_COPY, pos);
    i->result = dst;
    i->left = src;
}

void ir_emit_unary(IRProgram *ir, IROp op, Operand dst, Operand src, SourcePos pos)
{
    assert((op == IR_NEG || op == IR_NOT) && dst.kind == OPERAND_TEMP);
    assert(src.kind != OPERAND_NONE);
    IRInstr *i = new_instr(ir, op, pos);
    i->result = dst;
    i->left = src;
}

void ir_emit_binary(IRProgram *ir, IROp op, Operand dst, Operand left, Operand right, SourcePos pos)
{
    assert(op >= IR_ADD && op <= IR_OR);
    assert(dst.kind == OPERAND_TEMP);
    assert(left.kind != OPERAND_NONE && right.kind != OPERAND_NONE);
    IRInstr *i = new_instr(ir, op, pos);
    i->result = dst;
    i->left = left;
    i->right = right;
}

void ir_emit_print(IRProgram *ir, Operand value, SourcePos pos)
{
    assert(value.kind != OPERAND_NONE);
    IRInstr *i = new_instr(ir, IR_PRINT, pos);
    i->left = value;
}

void ir_emit_call_input(IRProgram *ir, Operand dst, const char *name, unsigned taint_mask, SourcePos pos)
{
    assert(dst.kind == OPERAND_TEMP);
    IRInstr *i = new_instr(ir, IR_CALL_INPUT, pos);
    i->result = dst;
    i->callee = name;
    i->taint_mask = taint_mask;
}

void ir_emit_call_sanitize(IRProgram *ir, Operand dst, Operand arg, const char *name, unsigned taint_mask, SourcePos pos)
{
    assert(dst.kind == OPERAND_TEMP);
    assert(arg.kind != OPERAND_NONE);
    IRInstr *i = new_instr(ir, IR_CALL_SANITIZE, pos);
    i->result = dst;
    i->left = arg;
    i->callee = name;
    i->taint_mask = taint_mask;
}

void ir_emit_call_sink(IRProgram *ir, Operand arg, const char *name, unsigned taint_mask, SourcePos pos)
{
    assert(arg.kind != OPERAND_NONE);
    IRInstr *i = new_instr(ir, IR_CALL_SINK, pos);
    i->left = arg;
    i->callee = name;
    i->taint_mask = taint_mask;
}

void ir_emit_label(IRProgram *ir, unsigned label, SourcePos pos)
{
    assert(label != 0);
    IRInstr *i = new_instr(ir, IR_LABEL, pos);
    i->label = label;
}

void ir_emit_jump(IRProgram *ir, unsigned label, SourcePos pos)
{
    assert(label != 0);
    IRInstr *i = new_instr(ir, IR_JUMP, pos);
    i->label = label;
}

void ir_emit_branch_false(IRProgram *ir, Operand cond, unsigned label, SourcePos pos)
{
    assert(cond.kind != OPERAND_NONE && label != 0);
    IRInstr *i = new_instr(ir, IR_BRANCH_FALSE, pos);
    i->left = cond;
    i->label = label;
}

void ir_emit_pc_push(IRProgram *ir, Operand cond, SourcePos pos)
{
    assert(cond.kind != OPERAND_NONE);
    IRInstr *i = new_instr(ir, IR_PC_PUSH, pos);
    i->left = cond;
}

void ir_emit_pc_pop(IRProgram *ir, SourcePos pos)
{
    (void)new_instr(ir, IR_PC_POP, pos);
}

void ir_free(IRProgram *ir)
{
    IRInstr *instr = ir->head;
    while (instr != NULL) {
        IRInstr *next = instr->next;
        free(instr);
        instr = next;
    }
    memset(ir, 0, sizeof(*ir));
}

int ir_verify(const IRProgram *ir)
{
    if (ir == NULL) {
        return 0;
    }
    unsigned max_label = ir->next_label;
    unsigned char *label_seen = NULL;
    if (max_label > 0) {
        label_seen = (unsigned char *)calloc(max_label + 1, 1);
        if (label_seen == NULL) {
            return 0;
        }
    }

    /* Pass 1: collect labels, check duplicates */
    int ok = 1;
    for (const IRInstr *i = ir->head; i != NULL; i = i->next) {
        if (i->op == IR_LABEL) {
            if (i->label == 0 || i->label >= max_label) {
                fprintf(stderr, "IR verify error: invalid label L%u\n", i->label);
                ok = 0;
            } else if (label_seen[i->label]) {
                fprintf(stderr, "IR verify error: duplicate label L%u\n", i->label);
                ok = 0;
            } else {
                label_seen[i->label] = 1;
            }
        }
    }

    /* Pass 2: verify jump/branch targets */
    for (const IRInstr *i = ir->head; i != NULL; i = i->next) {
        if (i->op == IR_JUMP || i->op == IR_BRANCH_FALSE) {
            if (i->label == 0 || i->label >= max_label || !label_seen[i->label]) {
                fprintf(stderr, "IR verify error: undefined label target L%u\n", i->label);
                ok = 0;
            }
        }
    }

    free(label_seen);
    return ok;
}

const char *ir_op_name(IROp op)
{
    switch (op) {
        case IR_COPY:          return "copy";
        case IR_NEG:           return "neg";
        case IR_NOT:           return "not";
        case IR_ADD:           return "add";
        case IR_SUB:           return "sub";
        case IR_MUL:           return "mul";
        case IR_DIV:           return "div";
        case IR_EQ:            return "eq";
        case IR_NE:            return "ne";
        case IR_LT:            return "lt";
        case IR_LE:            return "le";
        case IR_GT:            return "gt";
        case IR_GE:            return "ge";
        case IR_AND:           return "and";
        case IR_OR:            return "or";
        case IR_PRINT:         return "print";
        case IR_CALL_INPUT:    return "call_input";
        case IR_CALL_SANITIZE: return "call_sanitize";
        case IR_CALL_SINK:     return "call_sink";
        case IR_LABEL:         return "label";
        case IR_JUMP:          return "goto";
        case IR_BRANCH_FALSE:  return "if_false";
        case IR_PC_PUSH:       return "pc_push";
        case IR_PC_POP:        return "pc_pop";
    }
    return "unknown";
}

void ir_format_operand(Operand op, const SemanticContext *sem, char *buf, size_t buf_size)
{
    switch (op.kind) {
        case OPERAND_NONE:
            snprintf(buf, buf_size, "-");
            break;
        case OPERAND_CONST:
            snprintf(buf, buf_size, "%ld", op.value);
            break;
        case OPERAND_TEMP:
            snprintf(buf, buf_size, "t%u", op.id);
            break;
        case OPERAND_SYMBOL: {
            const Symbol *s = symtab_find_by_id(sem, op.id);
            if (s != NULL && s->name != NULL) {
                snprintf(buf, buf_size, "%s#%u", s->name, op.id);
            } else {
                snprintf(buf, buf_size, "sym#%u", op.id);
            }
            break;
        }
    }
}

void ir_format_instr(const IRInstr *i, const SemanticContext *sem, char *buf, size_t buf_size)
{
    char res[64], l[64], r[64];
    ir_format_operand(i->result, sem, res, sizeof(res));
    ir_format_operand(i->left, sem, l, sizeof(l));
    ir_format_operand(i->right, sem, r, sizeof(r));

    switch (i->op) {
        case IR_COPY:
            snprintf(buf, buf_size, "%s = copy %s", res, l);
            break;
        case IR_NEG:
        case IR_NOT:
            snprintf(buf, buf_size, "%s = %s %s", res, ir_op_name(i->op), l);
            break;
        case IR_ADD: case IR_SUB: case IR_MUL: case IR_DIV:
        case IR_EQ: case IR_NE: case IR_LT: case IR_LE:
        case IR_GT: case IR_GE: case IR_AND: case IR_OR:
            snprintf(buf, buf_size, "%s = %s %s, %s", res, ir_op_name(i->op), l, r);
            break;
        case IR_PRINT:
            snprintf(buf, buf_size, "print %s", l);
            break;
        case IR_CALL_INPUT:
            snprintf(buf, buf_size, "%s = call %s", res, i->callee ? i->callee : "input");
            break;
        case IR_CALL_SANITIZE:
            snprintf(buf, buf_size, "%s = call %s, %s", res, i->callee ? i->callee : "sanitize", l);
            break;
        case IR_CALL_SINK:
            snprintf(buf, buf_size, "call %s, %s", i->callee ? i->callee : "sink", l);
            break;
        case IR_LABEL:
            snprintf(buf, buf_size, "L%u:", i->label);
            break;
        case IR_JUMP:
            snprintf(buf, buf_size, "goto L%u", i->label);
            break;
        case IR_BRANCH_FALSE:
            snprintf(buf, buf_size, "if_false %s goto L%u", l, i->label);
            break;
        case IR_PC_PUSH:
            snprintf(buf, buf_size, "pc_push %s", l);
            break;
        case IR_PC_POP:
            snprintf(buf, buf_size, "pc_pop");
            break;
    }
}

void ir_dump(const IRProgram *ir, const SemanticContext *sem, FILE *out)
{
    char line[256];
    for (const IRInstr *i = ir->head; i != NULL; i = i->next) {
        ir_format_instr(i, sem, line, sizeof(line));
        if (i->op == IR_LABEL) {
            fprintf(out, "%s\n", line);
        } else {
            fprintf(out, "  %s\n", line);
        }
    }
}
