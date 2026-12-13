#include "symtab.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void symtab_init(SemanticContext *ctx)
{
    ctx->current = NULL;
    ctx->all_scopes = NULL;
    ctx->next_symbol_id = 1;
    ctx->error_count = 0;
}

void symtab_destroy(SemanticContext *ctx)
{
    Scope *scope = ctx->all_scopes;
    while (scope != NULL) {
        Scope *next_scope = scope->next_allocated;
        Symbol *sym = scope->symbols;
        while (sym != NULL) {
            Symbol *next_sym = sym->next;
            free(sym->name);
            free(sym);
            sym = next_sym;
        }
        free(scope);
        scope = next_scope;
    }
    ctx->current = NULL;
    ctx->all_scopes = NULL;
    ctx->next_symbol_id = 0;
    ctx->error_count = 0;
}

void symtab_enter_scope(SemanticContext *ctx)
{
    Scope *scope = (Scope *)calloc(1, sizeof(Scope));
    if (scope == NULL) {
        fprintf(stderr, "fatal: out of memory\n");
        exit(EXIT_FAILURE);
    }
    scope->parent = ctx->current;
    scope->depth = (ctx->current == NULL) ? 0 : ctx->current->depth + 1;
    scope->next_allocated = ctx->all_scopes;
    ctx->all_scopes = scope;
    ctx->current = scope;
}

void symtab_leave_scope(SemanticContext *ctx)
{
    if (ctx->current == NULL) {
        fprintf(stderr, "internal error: no scope to leave\n");
        abort();
    }
    ctx->current = ctx->current->parent;
}

Symbol *symtab_lookup_current(const SemanticContext *ctx, const char *name)
{
    if (ctx->current == NULL) {
        return NULL;
    }
    for (Symbol *s = ctx->current->symbols; s != NULL; s = s->next) {
        if (strcmp(s->name, name) == 0) {
            return s;
        }
    }
    return NULL;
}

Symbol *symtab_lookup(const SemanticContext *ctx, const char *name)
{
    for (Scope *scope = ctx->current; scope != NULL; scope = scope->parent) {
        for (Symbol *s = scope->symbols; s != NULL; s = s->next) {
            if (strcmp(s->name, name) == 0) {
                return s;
            }
        }
    }
    return NULL;
}

Symbol *symtab_declare(SemanticContext *ctx, const char *name, Type type, SourcePos pos)
{
    if (ctx->current == NULL) {
        fprintf(stderr, "internal error: declare without active scope\n");
        abort();
    }
    Symbol *sym = (Symbol *)calloc(1, sizeof(Symbol));
    if (sym == NULL) {
        fprintf(stderr, "fatal: out of memory\n");
        exit(EXIT_FAILURE);
    }
    sym->id = ctx->next_symbol_id++;
    sym->name = tl_strdup(name);
    sym->type = type;
    sym->declared_at = pos;
    sym->depth = ctx->current->depth;
    sym->next = ctx->current->symbols;
    ctx->current->symbols = sym;
    return sym;
}

const Symbol *symtab_find_by_id(const SemanticContext *ctx, unsigned id)
{
    if (ctx == NULL || id == 0) {
        return NULL;
    }
    for (Scope *scope = ctx->all_scopes; scope != NULL; scope = scope->next_allocated) {
        for (Symbol *s = scope->symbols; s != NULL; s = s->next) {
            if (s->id == id) {
                return s;
            }
        }
    }
    return NULL;
}
