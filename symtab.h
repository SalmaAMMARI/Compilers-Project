#ifndef TAINTLANG_SYMTAB_H
#define TAINTLANG_SYMTAB_H

#include "ast.h"

struct Symbol {
    unsigned id;
    char *name;
    Type type;
    SourcePos declared_at;
    int depth;
    struct Symbol *next;
};

typedef struct Scope {
    Symbol *symbols;
    struct Scope *parent;
    struct Scope *next_allocated;
    int depth;
} Scope;

typedef struct SemanticContext {
    Scope *current;
    Scope *all_scopes;
    unsigned next_symbol_id;
    int error_count;
} SemanticContext;

void symtab_init(SemanticContext *ctx);
void symtab_destroy(SemanticContext *ctx);

void symtab_enter_scope(SemanticContext *ctx);
void symtab_leave_scope(SemanticContext *ctx);

Symbol *symtab_lookup_current(const SemanticContext *ctx, const char *name);
Symbol *symtab_lookup(const SemanticContext *ctx, const char *name);
Symbol *symtab_declare(SemanticContext *ctx, const char *name, Type type, SourcePos pos);
const Symbol *symtab_find_by_id(const SemanticContext *ctx, unsigned id);

#endif
