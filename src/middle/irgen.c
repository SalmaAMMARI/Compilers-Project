#include "irgen.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

static void internal_error(SourcePos pos, const char *msg)
{
    fprintf(stderr, "IR generation internal error @ %d:%d: %s\n",
            pos.line, pos.column, msg);
    exit(EXIT_FAILURE);
}

static Operand symbol_operand(const Ast *id)
{
    if (id == NULL || id->kind != AST_ID ||
        id->binding == NULL || id->binding->id == 0) {
        internal_error(id ? id->pos : (SourcePos){0, 0}, "unbound identifier");
    }
    Operand op = {0};
    op.kind = OPERAND_SYMBOL;
    op.id = id->binding->id;
    return op;
}

static Operand translate_expr(IRProgram *ir, const Ast *expr);
static void translate_stmt(IRProgram *ir, const Ast *stmt);
static void translate_sequence(IRProgram *ir, const Ast *first);

static Operand translate_binary(IRProgram *ir, const Ast *node, IROp op)
{
    /* Separate statements enforce left-to-right postorder evaluation */
    Operand left = translate_expr(ir, node->a);
    Operand right = translate_expr(ir, node->b);
    Operand result = ir_fresh_temp(ir);
    ir_emit_binary(ir, op, result, left, right, node->pos);
    return result;
}

static Operand translate_logical(IRProgram *ir, const Ast *node, int is_and)
{
    Operand left = translate_expr(ir, node->a);
    Operand result = ir_fresh_temp(ir);
    unsigned skip_label = ir_fresh_label(ir);
    unsigned end_label = ir_fresh_label(ir);

    ir_emit_copy(ir, result, left, node->pos);
    if (is_and) {
        ir_emit_branch_false(ir, left, skip_label, node->pos);
        Operand right = translate_expr(ir, node->b);
        ir_emit_binary(ir, IR_AND, result, left, right, node->pos);
        ir_emit_label(ir, skip_label, node->pos);
    } else {
        ir_emit_branch_false(ir, left, skip_label, node->pos);
        ir_emit_jump(ir, end_label, node->pos);
        ir_emit_label(ir, skip_label, node->pos);
        Operand right = translate_expr(ir, node->b);
        ir_emit_binary(ir, IR_OR, result, left, right, node->pos);
    }
    ir_emit_label(ir, end_label, node->pos);
    return result;
}

static Operand translate_call_expr(IRProgram *ir, const Ast *node)
{
    switch (node->call_role) {
        case ROLE_SOURCE: {
            Operand result = ir_fresh_temp(ir);
            ir_emit_call_input(ir, result, node->text, node->call_taint_mask, node->pos);
            return result;
        }
        case ROLE_SANITIZER: {
            Operand arg = translate_expr(ir, node->a);
            Operand result = ir_fresh_temp(ir);
            ir_emit_call_sanitize(ir, result, arg, node->text, node->call_taint_mask, node->pos);
            return result;
        }
        default:
            internal_error(node->pos, "invalid call in expression position");
            return ir_const(0);
    }
}

static Operand translate_expr(IRProgram *ir, const Ast *expr)
{
    if (expr == NULL ||
        (expr->inferred_type != TYPE_INT && expr->inferred_type != TYPE_BOOL)) {
        internal_error(expr ? expr->pos : (SourcePos){0, 0}, "expression without valid type");
    }
    switch (expr->kind) {
        case AST_INT:
        case AST_BOOL:
            return ir_const(expr->value);
        case AST_ID:
            return symbol_operand(expr);
        case AST_NEG: {
            Operand v = translate_expr(ir, expr->a);
            Operand t = ir_fresh_temp(ir);
            ir_emit_unary(ir, IR_NEG, t, v, expr->pos);
            return t;
        }
        case AST_NOT: {
            Operand v = translate_expr(ir, expr->a);
            Operand t = ir_fresh_temp(ir);
            ir_emit_unary(ir, IR_NOT, t, v, expr->pos);
            return t;
        }
        case AST_ADD: return translate_binary(ir, expr, IR_ADD);
        case AST_SUB: return translate_binary(ir, expr, IR_SUB);
        case AST_MUL: return translate_binary(ir, expr, IR_MUL);
        case AST_DIV: return translate_binary(ir, expr, IR_DIV);
        case AST_EQ:  return translate_binary(ir, expr, IR_EQ);
        case AST_NE:  return translate_binary(ir, expr, IR_NE);
        case AST_LT:  return translate_binary(ir, expr, IR_LT);
        case AST_LE:  return translate_binary(ir, expr, IR_LE);
        case AST_GT:  return translate_binary(ir, expr, IR_GT);
        case AST_GE:  return translate_binary(ir, expr, IR_GE);
        case AST_AND: return translate_logical(ir, expr, 1);
        case AST_OR:  return translate_logical(ir, expr, 0);
        case AST_CALL: return translate_call_expr(ir, expr);
        default:
            internal_error(expr->pos, "unexpected AST node in expression");
            return ir_const(0);
    }
}

static void translate_if(IRProgram *ir, const Ast *stmt)
{
    assert(stmt->a != NULL && stmt->b != NULL && stmt->c != NULL);
    /* Reserve both labels before translating bodies (Ch 6 invariant) */
    unsigned else_label = ir_fresh_label(ir);
    unsigned end_label = ir_fresh_label(ir);

    Operand cond = translate_expr(ir, stmt->a);
    ir_emit_pc_push(ir, cond, stmt->a->pos);
    ir_emit_branch_false(ir, cond, else_label, stmt->pos);
    translate_stmt(ir, stmt->b);
    ir_emit_jump(ir, end_label, stmt->pos);
    ir_emit_label(ir, else_label, stmt->pos);
    translate_stmt(ir, stmt->c);
    ir_emit_label(ir, end_label, stmt->pos);
    ir_emit_pc_pop(ir, stmt->pos);
}

static void translate_while(IRProgram *ir, const Ast *stmt)
{
    assert(stmt->a != NULL && stmt->b != NULL);
    /* Reserve both labels before translating body; test AFTER loop label (Ch 6) */
    unsigned test_label = ir_fresh_label(ir);
    unsigned end_label = ir_fresh_label(ir);

    ir_emit_label(ir, test_label, stmt->pos);
    Operand cond = translate_expr(ir, stmt->a);
    ir_emit_branch_false(ir, cond, end_label, stmt->pos);
    ir_emit_pc_push(ir, cond, stmt->a->pos);
    translate_stmt(ir, stmt->b);
    ir_emit_pc_pop(ir, stmt->pos);
    ir_emit_jump(ir, test_label, stmt->pos);
    ir_emit_label(ir, end_label, stmt->pos);
}

static void translate_stmt(IRProgram *ir, const Ast *stmt)
{
    if (stmt == NULL) {
        return;
    }
    switch (stmt->kind) {
        case AST_LET:
        case AST_ASSIGN: {
            Operand value = translate_expr(ir, stmt->b);
            Operand target = symbol_operand(stmt->a);
            ir_emit_copy(ir, target, value, stmt->pos);
            break;
        }
        case AST_PRINT: {
            Operand value = translate_expr(ir, stmt->a);
            ir_emit_print(ir, value, stmt->pos);
            break;
        }
        case AST_CALL:
            if (stmt->call_role == ROLE_SINK) {
                Operand arg = translate_expr(ir, stmt->a);
                ir_emit_call_sink(ir, arg, stmt->text, stmt->call_taint_mask, stmt->pos);
            } else {
                (void)translate_call_expr(ir, stmt);
            }
            break;
        case AST_BLOCK:
            translate_sequence(ir, stmt->a);
            break;
        case AST_IF:
            translate_if(ir, stmt);
            break;
        case AST_WHILE:
            translate_while(ir, stmt);
            break;
        default:
            internal_error(stmt->pos, "unexpected AST node in statement");
            break;
    }
}

static void translate_sequence(IRProgram *ir, const Ast *first)
{
    for (const Ast *stmt = first; stmt != NULL; stmt = stmt->next) {
        translate_stmt(ir, stmt);
    }
}

int ir_generate(const Ast *program, int semantic_errors, IRProgram *ir)
{
    assert(ir != NULL && ir->head == NULL && ir->tail == NULL);
    if (semantic_errors != 0) {
        return 0;
    }
    if (program == NULL || program->kind != AST_PROGRAM) {
        internal_error(program ? program->pos : (SourcePos){0, 0}, "expected AST_PROGRAM");
    }
    ir->next_temp = 1;
    ir->next_label = 1;
    ir->instr_count = 0;
    translate_sequence(ir, program->a);
    return 1;
}
