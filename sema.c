#include "sema.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

typedef struct BuiltinSpec {
    const char *name;
    BuiltinRole role;
    int arity;
    Type arg_type;
    Type ret_type;
    unsigned taint_mask;
} BuiltinSpec;

static const BuiltinSpec BUILTINS[] = {
    { "input",         ROLE_SOURCE,    0, TYPE_VOID, TYPE_INT,  TAINT_ALL  },
    { "sanitize",      ROLE_SANITIZER, 1, TYPE_INT,  TYPE_INT,  TAINT_ALL  },
    { "sanitize_sql",  ROLE_SANITIZER, 1, TYPE_INT,  TYPE_INT,  TAINT_SQL  },
    { "sanitize_html", ROLE_SANITIZER, 1, TYPE_INT,  TYPE_INT,  TAINT_HTML },
    { "sanitize_cmd",  ROLE_SANITIZER, 1, TYPE_INT,  TYPE_INT,  TAINT_CMD  },
    { "query",         ROLE_SINK,      1, TYPE_INT,  TYPE_VOID, TAINT_SQL  },
    { "render",        ROLE_SINK,      1, TYPE_INT,  TYPE_VOID, TAINT_HTML },
    { "exec",          ROLE_SINK,      1, TYPE_INT,  TYPE_VOID, TAINT_CMD  },
    { NULL,            ROLE_NONE,      0, TYPE_VOID, TYPE_VOID, TAINT_NONE }
};

static const BuiltinSpec *find_builtin(const char *name)
{
    for (int i = 0; BUILTINS[i].name != NULL; ++i) {
        if (strcmp(BUILTINS[i].name, name) == 0) {
            return &BUILTINS[i];
        }
    }
    return NULL;
}

static void semantic_error(SemanticContext *ctx, SourcePos pos, const char *fmt, ...)
{
    va_list args;
    ctx->error_count += 1;
    fprintf(stderr, "semantic error @ %d:%d: ", pos.line, pos.column);
    va_start(args, fmt);
    vfprintf(stderr, fmt, args);
    va_end(args);
    fputc('\n', stderr);
}

static Type set_type(Ast *node, Type t)
{
    node->inferred_type = t;
    return t;
}

static Type check_expr(SemanticContext *ctx, Ast *expr);
static void check_stmt(SemanticContext *ctx, Ast *stmt);

static Type check_identifier(SemanticContext *ctx, Ast *expr)
{
    Symbol *sym = symtab_lookup(ctx, expr->text);
    expr->binding = sym;
    if (sym == NULL) {
        semantic_error(ctx, expr->pos, "undeclared identifier '%s'", expr->text);
        return set_type(expr, TYPE_ERROR);
    }
    return set_type(expr, sym->type);
}

static Type check_unary(SemanticContext *ctx, Ast *expr, const char *op_name, Type expected)
{
    Type operand = check_expr(ctx, expr->a);
    if (operand == TYPE_ERROR) {
        return set_type(expr, TYPE_ERROR);
    }
    if (operand != expected) {
        semantic_error(ctx, expr->pos,
                       "operator '%s': expected %s, got %s",
                       op_name, type_name(expected), type_name(operand));
        return set_type(expr, TYPE_ERROR);
    }
    return set_type(expr, expected);
}

static Type check_binary(SemanticContext *ctx, Ast *expr, const char *op_name,
                         Type expected_operand, Type result_type)
{
    Type left = check_expr(ctx, expr->a);
    Type right = check_expr(ctx, expr->b);
    if (left == TYPE_ERROR || right == TYPE_ERROR) {
        return set_type(expr, TYPE_ERROR);
    }
    if (left != expected_operand || right != expected_operand) {
        semantic_error(ctx, expr->pos,
                       "operator '%s': expected %s x %s, got %s x %s",
                       op_name,
                       type_name(expected_operand), type_name(expected_operand),
                       type_name(left), type_name(right));
        return set_type(expr, TYPE_ERROR);
    }
    return set_type(expr, result_type);
}

static Type check_equality(SemanticContext *ctx, Ast *expr, const char *op_name)
{
    Type left = check_expr(ctx, expr->a);
    Type right = check_expr(ctx, expr->b);
    if (left == TYPE_ERROR || right == TYPE_ERROR) {
        return set_type(expr, TYPE_ERROR);
    }
    if (left != right || (left != TYPE_INT && left != TYPE_BOOL)) {
        semantic_error(ctx, expr->pos,
                       "operator '%s': expected matching int or bool operands, got %s and %s",
                       op_name, type_name(left), type_name(right));
        return set_type(expr, TYPE_ERROR);
    }
    return set_type(expr, TYPE_BOOL);
}

static Type check_call(SemanticContext *ctx, Ast *node, int as_stmt)
{
    const BuiltinSpec *spec = find_builtin(node->text);
    int actual_arity = (node->a != NULL) ? 1 : 0;

    if (spec == NULL) {
        if (node->a != NULL) {
            check_expr(ctx, node->a);
        }
        semantic_error(ctx, node->pos, "unknown function '%s'", node->text);
        return set_type(node, TYPE_ERROR);
    }

    node->call_role = spec->role;
    node->call_taint_mask = spec->taint_mask;

    if (actual_arity != spec->arity) {
        if (node->a != NULL) {
            check_expr(ctx, node->a);
        }
        semantic_error(ctx, node->pos,
                       "function '%s' expects %d argument(s), got %d",
                       spec->name, spec->arity, actual_arity);
        return set_type(node, TYPE_ERROR);
    }

    if (spec->arity == 1) {
        Type arg_t = check_expr(ctx, node->a);
        if (arg_t == TYPE_ERROR) {
            return set_type(node, TYPE_ERROR);
        }
        if (arg_t != spec->arg_type) {
            semantic_error(ctx, node->a->pos,
                           "function '%s': expected argument of type %s, got %s",
                           spec->name, type_name(spec->arg_type), type_name(arg_t));
            return set_type(node, TYPE_ERROR);
        }
    }

    if (!as_stmt && spec->ret_type == TYPE_VOID) {
        semantic_error(ctx, node->pos,
                       "function '%s' returns void and cannot be used as an expression",
                       spec->name);
        return set_type(node, TYPE_ERROR);
    }

    return set_type(node, spec->ret_type);
}

static Type check_expr(SemanticContext *ctx, Ast *expr)
{
    if (expr == NULL) {
        return TYPE_ERROR;
    }
    switch (expr->kind) {
        case AST_INT:  return set_type(expr, TYPE_INT);
        case AST_BOOL: return set_type(expr, TYPE_BOOL);
        case AST_ID:   return check_identifier(ctx, expr);
        case AST_NEG:  return check_unary(ctx, expr, "-", TYPE_INT);
        case AST_NOT:  return check_unary(ctx, expr, "!", TYPE_BOOL);
        case AST_ADD:  return check_binary(ctx, expr, "+", TYPE_INT, TYPE_INT);
        case AST_SUB:  return check_binary(ctx, expr, "-", TYPE_INT, TYPE_INT);
        case AST_MUL:  return check_binary(ctx, expr, "*", TYPE_INT, TYPE_INT);
        case AST_DIV:  return check_binary(ctx, expr, "/", TYPE_INT, TYPE_INT);
        case AST_LT:   return check_binary(ctx, expr, "<", TYPE_INT, TYPE_BOOL);
        case AST_LE:   return check_binary(ctx, expr, "<=", TYPE_INT, TYPE_BOOL);
        case AST_GT:   return check_binary(ctx, expr, ">", TYPE_INT, TYPE_BOOL);
        case AST_GE:   return check_binary(ctx, expr, ">=", TYPE_INT, TYPE_BOOL);
        case AST_EQ:   return check_equality(ctx, expr, "==");
        case AST_NE:   return check_equality(ctx, expr, "!=");
        case AST_AND:  return check_binary(ctx, expr, "&&", TYPE_BOOL, TYPE_BOOL);
        case AST_OR:   return check_binary(ctx, expr, "||", TYPE_BOOL, TYPE_BOOL);
        case AST_CALL: return check_call(ctx, expr, 0);
        default:
            semantic_error(ctx, expr->pos, "internal error: non-expression AST node");
            return set_type(expr, TYPE_ERROR);
    }
}

static void check_let(SemanticContext *ctx, Ast *node)
{
    Ast *name_node = node->a;
    /* Check initializer BEFORE declaring name (Chapter 5 rule R3) */
    Type init_type = check_expr(ctx, node->b);

    if (init_type == TYPE_VOID) {
        semantic_error(ctx, node->b->pos,
                       "cannot initialize variable '%s' with void expression",
                       name_node->text);
        init_type = TYPE_ERROR;
    }

    Symbol *previous = symtab_lookup_current(ctx, name_node->text);
    if (previous != NULL) {
        semantic_error(ctx, name_node->pos,
                       "redeclaration of '%s'; previous declaration @ %d:%d",
                       name_node->text,
                       previous->declared_at.line,
                       previous->declared_at.column);
        name_node->inferred_type = TYPE_ERROR;
        return;
    }

    /* Insert even if TYPE_ERROR to prevent cascading errors */
    Symbol *sym = symtab_declare(ctx, name_node->text, init_type, name_node->pos);
    name_node->binding = sym;
    name_node->inferred_type = init_type;
}

static void check_assign(SemanticContext *ctx, Ast *node)
{
    Ast *target = node->a;
    Symbol *sym = symtab_lookup(ctx, target->text);
    Type val_type = check_expr(ctx, node->b);

    if (sym == NULL) {
        semantic_error(ctx, target->pos,
                       "assignment to undeclared identifier '%s'", target->text);
        target->inferred_type = TYPE_ERROR;
        return;
    }

    target->binding = sym;
    target->inferred_type = sym->type;

    if (val_type == TYPE_ERROR || sym->type == TYPE_ERROR) {
        return;
    }
    if (sym->type != val_type) {
        semantic_error(ctx, node->pos,
                       "assignment to '%s': expected %s, got %s",
                       target->text, type_name(sym->type), type_name(val_type));
    }
}

static void check_sequence(SemanticContext *ctx, Ast *first)
{
    for (Ast *stmt = first; stmt != NULL; stmt = stmt->next) {
        check_stmt(ctx, stmt);
    }
}

static void check_block(SemanticContext *ctx, Ast *block)
{
    symtab_enter_scope(ctx);
    check_sequence(ctx, block->a);
    symtab_leave_scope(ctx);
}

static void check_control_body(SemanticContext *ctx, Ast *body)
{
    if (body == NULL) {
        return;
    }
    if (body->kind == AST_BLOCK) {
        check_block(ctx, body);
        return;
    }
    symtab_enter_scope(ctx);
    check_stmt(ctx, body);
    symtab_leave_scope(ctx);
}

static void require_bool(SemanticContext *ctx, Ast *cond, const char *construct)
{
    Type t = check_expr(ctx, cond);
    if (t == TYPE_ERROR) {
        return;
    }
    if (t != TYPE_BOOL) {
        semantic_error(ctx, cond->pos,
                       "condition of '%s': expected bool, got %s",
                       construct, type_name(t));
    }
}

static void check_stmt(SemanticContext *ctx, Ast *stmt)
{
    if (stmt == NULL) {
        return;
    }
    switch (stmt->kind) {
        case AST_LET:
            check_let(ctx, stmt);
            break;
        case AST_ASSIGN:
            check_assign(ctx, stmt);
            break;
        case AST_PRINT: {
            Type t = check_expr(ctx, stmt->a);
            if (t == TYPE_VOID) {
                semantic_error(ctx, stmt->a->pos, "cannot print void expression");
            }
            break;
        }
        case AST_CALL:
            check_call(ctx, stmt, 1);
            break;
        case AST_BLOCK:
            check_block(ctx, stmt);
            break;
        case AST_IF:
            require_bool(ctx, stmt->a, "if");
            check_control_body(ctx, stmt->b);
            check_control_body(ctx, stmt->c);
            break;
        case AST_WHILE:
            require_bool(ctx, stmt->a, "while");
            check_control_body(ctx, stmt->b);
            break;
        default:
            semantic_error(ctx, stmt->pos, "internal error: non-statement AST node");
            break;
    }
}

int semantic_check_program(SemanticContext *ctx, Ast *program)
{
    symtab_enter_scope(ctx);
    check_sequence(ctx, program->a);
    symtab_leave_scope(ctx);
    return ctx->error_count;
}
