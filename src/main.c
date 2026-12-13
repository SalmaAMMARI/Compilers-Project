#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ast.h"
#include "cfg.h"
#include "interp.h"
#include "ir.h"
#include "irgen.h"
#include "parser.tab.h"
#include "riscv.h"
#include "sema.h"
#include "symtab.h"
#include "taint.h"

extern FILE *yyin;
extern int yylex(void);
extern int yyparse(void);
extern Ast *tl_parse_root;
extern int tl_lex_errors;
extern int tl_parse_errors;
extern void tl_lexer_reset(void);

static const char *token_name(int tok)
{
    switch (tok) {
        case LET:      return "LET";
        case IF:       return "IF";
        case ELSE:     return "ELSE";
        case WHILE:    return "WHILE";
        case PRINT:    return "PRINT";
        case INT:      return "INT";
        case BOOL_LIT: return "BOOL";
        case ID:       return "ID";
        case ASSIGN:   return "ASSIGN";
        case EQ:       return "EQ";
        case NE:       return "NE";
        case LT:       return "LT";
        case LE:       return "LE";
        case GT:       return "GT";
        case GE:       return "GE";
        case AND:      return "AND";
        case OR:       return "OR";
        case NOT:      return "NOT";
        case PLUS:     return "PLUS";
        case MINUS:    return "MINUS";
        case STAR:     return "STAR";
        case SLASH:    return "SLASH";
        case LPAREN:   return "LPAREN";
        case RPAREN:   return "RPAREN";
        case LBRACE:   return "LBRACE";
        case RBRACE:   return "RBRACE";
        case SEMI:     return "SEMI";
        default:       return "TOKEN";
    }
}

static void print_usage(const char *prog)
{
    fprintf(stderr,
            "Usage: %s [options] <file.tl>\n"
            "Options:\n"
            "  --run          Execute MiniIR if there are no errors\n"
            "  --dump-tokens  Print lexer token stream and exit\n"
            "  --dump-ast     Print annotated AST\n"
            "  --dump-ir      Print MiniIR\n"
            "  --dump-cfg     Print CFG basic blocks\n"
            "  --dump-json    Print CFG + taint analysis JSON (for viewer.html)\n"
            "  --dump-riscv   Emit RV32IM RISC-V assembly (for RARS)\n",
            prog);
}

int main(int argc, char **argv)
{
    int opt_run = 0;
    int opt_dump_tokens = 0;
    int opt_dump_ast = 0;
    int opt_dump_ir = 0;
    int opt_dump_cfg = 0;
    int opt_dump_json = 0;
    int opt_dump_riscv = 0;
    const char *filename = NULL;

    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--run") == 0) opt_run = 1;
        else if (strcmp(argv[i], "--dump-tokens") == 0) opt_dump_tokens = 1;
        else if (strcmp(argv[i], "--dump-ast") == 0) opt_dump_ast = 1;
        else if (strcmp(argv[i], "--dump-ir") == 0) opt_dump_ir = 1;
        else if (strcmp(argv[i], "--dump-cfg") == 0) opt_dump_cfg = 1;
        else if (strcmp(argv[i], "--dump-json") == 0) opt_dump_json = 1;
        else if (strcmp(argv[i], "--dump-riscv") == 0) opt_dump_riscv = 1;
        else if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            print_usage(argv[0]);
            return 0;
        } else if (argv[i][0] == '-') {
            fprintf(stderr, "unknown option: %s\n", argv[i]);
            print_usage(argv[0]);
            return 1;
        } else {
            filename = argv[i];
        }
    }

    if (filename != NULL) {
        yyin = fopen(filename, "r");
        if (yyin == NULL) {
            fprintf(stderr, "error: cannot open file '%s'\n", filename);
            return 1;
        }
    } else {
        yyin = stdin;
    }

    tl_lexer_reset();

    if (opt_dump_tokens) {
        int tok;
        while ((tok = yylex()) != 0) {
            printf("%-8s", token_name(tok));
            if (tok == INT) {
                printf(" value=%ld", yylval.ival);
            } else if (tok == BOOL_LIT) {
                printf(" value=%s", yylval.ival ? "true" : "false");
            } else if (tok == ID) {
                printf(" lexeme=\"%s\"", yylval.sval);
                free(yylval.sval);
            }
            printf(" @ %d:%d\n", yylloc.first_line, yylloc.first_column);
        }
        if (filename != NULL) fclose(yyin);
        return (tl_lex_errors != 0) ? 1 : 0;
    }

    tl_parse_root = NULL;
    tl_parse_errors = 0;
    int parse_status = yyparse();
    if (filename != NULL) fclose(yyin);

    if (parse_status != 0 || tl_lex_errors != 0 || tl_parse_errors != 0 || tl_parse_root == NULL) {
        ast_free(tl_parse_root);
        return 1;
    }

    SemanticContext sem;
    symtab_init(&sem);
    int sem_errors = semantic_check_program(&sem, tl_parse_root);

    if (opt_dump_ast) {
        ast_dump(tl_parse_root, stdout, 0);
    }

    if (sem_errors != 0) {
        fprintf(stderr, "%d semantic error(s)\n", sem_errors);
        ast_free(tl_parse_root);
        symtab_destroy(&sem);
        return 1;
    }

    IRProgram ir = {0};
    if (!ir_generate(tl_parse_root, sem_errors, &ir) || !ir_verify(&ir)) {
        ir_free(&ir);
        ast_free(tl_parse_root);
        symtab_destroy(&sem);
        return 1;
    }

    if (opt_dump_ir) {
        ir_dump(&ir, &sem, stdout);
    }

    CFG cfg;
    cfg_build(&cfg, &ir);

    if (opt_dump_cfg) {
        cfg_dump(&cfg, &sem, stdout);
    }

    TaintResult taint;
    int violations = taint_analyze(&cfg, &ir, &sem, &taint);

    if (opt_dump_json) {
        taint_dump_json(&cfg, &ir, &sem, &taint, filename, stdout);
    } else {
        taint_print_report(&taint, stderr);
    }

    int exit_code = (violations > 0) ? 1 : 0;

    if (violations == 0) {
        if (opt_dump_riscv) {
            riscv_emit(&ir, &sem, stdout);
        }
        if (opt_run) {
            if (ir_interpret(&ir, &sem, stdin, stdout) != 0) {
                exit_code = 1;
            }
        }
    } else if (opt_dump_riscv || opt_run) {
        fprintf(stderr, "aborted code generation / execution due to %d taint violation(s)\n", violations);
    }

    taint_free(&taint);
    cfg_free(&cfg);
    ir_free(&ir);
    ast_free(tl_parse_root);
    symtab_destroy(&sem);
    return exit_code;
}
