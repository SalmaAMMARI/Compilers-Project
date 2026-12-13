#include "ast.h"
#include "symtab.h"

#include <stdlib.h>
#include <string.h>

char *tl_strdup(const char *s)
{
    if (s == NULL) {
        return NULL;
    }
    size_t len = strlen(s) + 1;
    char *copy = (char *)malloc(len);
    if (copy == NULL) {
        fprintf(stderr, "fatal: out of memory\n");
        exit(EXIT_FAILURE);
    }
    memcpy(copy, s, len);
    return copy;
}

const char *type_name(Type type)
{
    switch (type) {
        case TYPE_INT:   return "int";
        case TYPE_BOOL:  return "bool";
        case TYPE_VOID:  return "void";
        case TYPE_ERROR: return "error";
    }
    return "<unknown>";
}

Ast *ast_new(AstKind kind, SourcePos pos)
{
    Ast *node = (Ast *)calloc(1, sizeof(Ast));
    if (node == NULL) {
        fprintf(stderr, "fatal: out of memory\n");
        exit(EXIT_FAILURE);
    }
    node->kind = kind;
    node->pos = pos;
    node->inferred_type = TYPE_ERROR;
    return node;
}

Ast *ast_int(long value, SourcePos pos)
{
    Ast *node = ast_new(AST_INT, pos);
    node->value = value;
    return node;
}

Ast *ast_bool(int value, SourcePos pos)
{
    Ast *node = ast_new(AST_BOOL, pos);
    node->value = value ? 1 : 0;
    return node;
}

Ast *ast_id(const char *name, SourcePos pos)
{
    Ast *node = ast_new(AST_ID, pos);
    node->text = tl_strdup(name);
    return node;
}

Ast *ast_unary(AstKind kind, Ast *operand, SourcePos pos)
{
    Ast *node = ast_new(kind, pos);
    node->a = operand;
    return node;
}

Ast *ast_binary(AstKind kind, Ast *left, Ast *right, SourcePos pos)
{
    Ast *node = ast_new(kind, pos);
    node->a = left;
    node->b = right;
    return node;
}

Ast *ast_call(const char *name, Ast *arg, SourcePos pos)
{
    Ast *node = ast_new(AST_CALL, pos);
    node->text = tl_strdup(name);
    node->a = arg;
    return node;
}

Ast *ast_let(Ast *id, Ast *init, SourcePos pos)
{
    Ast *node = ast_new(AST_LET, pos);
    node->a = id;
    node->b = init;
    return node;
}

Ast *ast_assign(Ast *id, Ast *expr, SourcePos pos)
{
    Ast *node = ast_new(AST_ASSIGN, pos);
    node->a = id;
    node->b = expr;
    return node;
}

Ast *ast_print(Ast *expr, SourcePos pos)
{
    Ast *node = ast_new(AST_PRINT, pos);
    node->a = expr;
    return node;
}

Ast *ast_if(Ast *cond, Ast *then_branch, Ast *else_branch, SourcePos pos)
{
    Ast *node = ast_new(AST_IF, pos);
    node->a = cond;
    node->b = then_branch;
    node->c = else_branch;
    return node;
}

Ast *ast_while(Ast *cond, Ast *body, SourcePos pos)
{
    Ast *node = ast_new(AST_WHILE, pos);
    node->a = cond;
    node->b = body;
    return node;
}

Ast *ast_block(Ast *first_stmt, SourcePos pos)
{
    Ast *node = ast_new(AST_BLOCK, pos);
    node->a = first_stmt;
    return node;
}

Ast *ast_program(Ast *first_stmt, SourcePos pos)
{
    Ast *node = ast_new(AST_PROGRAM, pos);
    node->a = first_stmt;
    return node;
}

Ast *ast_append(Ast *list, Ast *item)
{
    if (item == NULL) {
        return list;
    }
    if (list == NULL) {
        return item;
    }
    Ast *cur = list;
    while (cur->next != NULL) {
        cur = cur->next;
    }
    cur->next = item;
    return list;
}

void ast_free(Ast *node)
{
    while (node != NULL) {
        Ast *next = node->next;
        ast_free(node->a);
        ast_free(node->b);
        ast_free(node->c);
        free(node->text);
        free(node);
        node = next;
    }
}

static const char *ast_kind_name(AstKind kind)
{
    switch (kind) {
        case AST_PROGRAM: return "PROGRAM";
        case AST_BLOCK:   return "BLOCK";
        case AST_LET:     return "LET";
        case AST_ASSIGN:  return "ASSIGN";
        case AST_PRINT:   return "PRINT";
        case AST_CALL:    return "CALL";
        case AST_IF:      return "IF";
        case AST_WHILE:   return "WHILE";
        case AST_INT:     return "INT";
        case AST_BOOL:    return "BOOL";
        case AST_ID:      return "ID";
        case AST_NEG:     return "NEG";
        case AST_NOT:     return "NOT";
        case AST_ADD:     return "ADD";
        case AST_SUB:     return "SUB";
        case AST_MUL:     return "MUL";
        case AST_DIV:     return "DIV";
        case AST_EQ:      return "EQ";
        case AST_NE:      return "NE";
        case AST_LT:      return "LT";
        case AST_LE:      return "LE";
        case AST_GT:      return "GT";
        case AST_GE:      return "GE";
        case AST_AND:     return "AND";
        case AST_OR:      return "OR";
    }
    return "UNKNOWN";
}

static void print_indent(FILE *out, int indent)
{
    for (int i = 0; i < indent; ++i) {
        fputs("  ", out);
    }
}

void ast_dump(const Ast *node, FILE *out, int indent)
{
    for (const Ast *cur = node; cur != NULL; cur = cur->next) {
        print_indent(out, indent);
        fprintf(out, "%s", ast_kind_name(cur->kind));
        if (cur->kind == AST_INT) {
            fprintf(out, "(%ld)", cur->value);
        } else if (cur->kind == AST_BOOL) {
            fprintf(out, "(%s)", cur->value ? "true" : "false");
        } else if (cur->kind == AST_ID) {
            if (cur->binding != NULL) {
                fprintf(out, "(%s -> #%u)", cur->text, cur->binding->id);
            } else {
                fprintf(out, "(%s)", cur->text ? cur->text : "");
            }
        } else if (cur->kind == AST_CALL) {
            fprintf(out, "(%s)", cur->text ? cur->text : "");
        }
        if (cur->inferred_type != TYPE_ERROR &&
            cur->kind != AST_PROGRAM && cur->kind != AST_BLOCK &&
            cur->kind != AST_IF && cur->kind != AST_WHILE &&
            cur->kind != AST_PRINT) {
            fprintf(out, " : %s", type_name(cur->inferred_type));
        }
        fprintf(out, " @ %d:%d\n", cur->pos.line, cur->pos.column);
        if (cur->a != NULL) ast_dump(cur->a, out, indent + 1);
        if (cur->b != NULL) ast_dump(cur->b, out, indent + 1);
        if (cur->c != NULL) ast_dump(cur->c, out, indent + 1);
    }
}
