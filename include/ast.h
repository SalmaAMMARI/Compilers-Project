#ifndef TAINTLANG_AST_H
#define TAINTLANG_AST_H

#include <stdio.h>

typedef struct SourcePos {
    int line;
    int column;
} SourcePos;

typedef enum Type {
    TYPE_INT,
    TYPE_BOOL,
    TYPE_VOID,
    TYPE_ERROR
} Type;

typedef struct Symbol Symbol;

typedef enum AstKind {
    AST_PROGRAM,
    AST_BLOCK,
    AST_LET,
    AST_ASSIGN,
    AST_PRINT,
    AST_CALL,
    AST_IF,
    AST_WHILE,
    AST_INT,
    AST_BOOL,
    AST_ID,
    AST_NEG,
    AST_NOT,
    AST_ADD,
    AST_SUB,
    AST_MUL,
    AST_DIV,
    AST_EQ,
    AST_NE,
    AST_LT,
    AST_LE,
    AST_GT,
    AST_GE,
    AST_AND,
    AST_OR
} AstKind;

/* Bitmask taint kinds */
#define TAINT_NONE  0u
#define TAINT_SQL   (1u << 0)
#define TAINT_HTML  (1u << 1)
#define TAINT_CMD   (1u << 2)
#define TAINT_ALL   (TAINT_SQL | TAINT_HTML | TAINT_CMD)

typedef enum BuiltinRole {
    ROLE_NONE = 0,
    ROLE_SOURCE,
    ROLE_SANITIZER,
    ROLE_SINK
} BuiltinRole;

typedef struct Ast {
    AstKind kind;
    long value;
    char *text;

    struct Ast *a;
    struct Ast *b;
    struct Ast *c;
    struct Ast *next;

    SourcePos pos;
    Type inferred_type;
    Symbol *binding;

    /* Annotated by semantic analysis for AST_CALL */
    BuiltinRole call_role;
    unsigned call_taint_mask;
} Ast;

char *tl_strdup(const char *s);

Ast *ast_new(AstKind kind, SourcePos pos);
Ast *ast_int(long value, SourcePos pos);
Ast *ast_bool(int value, SourcePos pos);
Ast *ast_id(const char *name, SourcePos pos);
Ast *ast_unary(AstKind kind, Ast *operand, SourcePos pos);
Ast *ast_binary(AstKind kind, Ast *left, Ast *right, SourcePos pos);
Ast *ast_call(const char *name, Ast *arg, SourcePos pos);
Ast *ast_let(Ast *id, Ast *init, SourcePos pos);
Ast *ast_assign(Ast *id, Ast *expr, SourcePos pos);
Ast *ast_print(Ast *expr, SourcePos pos);
Ast *ast_if(Ast *cond, Ast *then_branch, Ast *else_branch, SourcePos pos);
Ast *ast_while(Ast *cond, Ast *body, SourcePos pos);
Ast *ast_block(Ast *first_stmt, SourcePos pos);
Ast *ast_program(Ast *first_stmt, SourcePos pos);
Ast *ast_append(Ast *list, Ast *item);

void ast_free(Ast *node);
void ast_dump(const Ast *node, FILE *out, int indent);
const char *type_name(Type type);

#endif
