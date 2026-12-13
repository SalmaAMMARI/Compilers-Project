%locations
%define parse.error verbose

%{
#include <stdio.h>
#include <stdlib.h>
#include "ast.h"

int yylex(void);
void yyerror(const char *msg);

Ast *tl_parse_root = NULL;
int tl_parse_errors = 0;
%}

%code {
static SourcePos pos_of(YYLTYPE loc)
{
    SourcePos p = { loc.first_line, loc.first_column };
    return p;
}
}

%union {
    long ival;
    char *sval;
    struct Ast *node;
}

%token LET IF ELSE WHILE PRINT
%token <ival> INT BOOL_LIT
%token <sval> ID
%token ASSIGN
%token EQ NE LT LE GT GE
%token AND OR NOT
%token PLUS MINUS STAR SLASH
%token LPAREN RPAREN LBRACE RBRACE SEMI

%type <node> program stmt_list stmt block expr call opt_arg

%left OR
%left AND
%left EQ NE
%left LT LE GT GE
%left PLUS MINUS
%left STAR SLASH
%right UMINUS NOT

%destructor { free($$); } <sval>
%destructor { ast_free($$); } <node>
%destructor { (void)$$; } program

%start program

%%

program:
    stmt_list {
        tl_parse_root = ast_program($1, (SourcePos){1, 1});
        $$ = tl_parse_root;
    }
    ;

stmt_list:
    /* empty */ {
        $$ = NULL;
    }
    | stmt_list stmt {
        $$ = ast_append($1, $2);
    }
    ;

stmt:
    LET ID ASSIGN expr SEMI {
        Ast *id_node = ast_id($2, pos_of(@2));
        free($2);
        $$ = ast_let(id_node, $4, pos_of(@1));
    }
    | ID ASSIGN expr SEMI {
        Ast *id_node = ast_id($1, pos_of(@1));
        free($1);
        $$ = ast_assign(id_node, $3, pos_of(@1));
    }
    | PRINT expr SEMI {
        $$ = ast_print($2, pos_of(@1));
    }
    | call SEMI {
        $$ = $1;
    }
    | IF LPAREN expr RPAREN stmt ELSE stmt {
        $$ = ast_if($3, $5, $7, pos_of(@1));
    }
    | WHILE LPAREN expr RPAREN stmt {
        $$ = ast_while($3, $5, pos_of(@1));
    }
    | block {
        $$ = $1;
    }
    | error SEMI {
        yyerrok;
        $$ = NULL;
    }
    ;

block:
    LBRACE stmt_list RBRACE {
        $$ = ast_block($2, pos_of(@1));
    }
    ;

expr:
    expr OR expr {
        $$ = ast_binary(AST_OR, $1, $3, pos_of(@2));
    }
    | expr AND expr {
        $$ = ast_binary(AST_AND, $1, $3, pos_of(@2));
    }
    | expr EQ expr {
        $$ = ast_binary(AST_EQ, $1, $3, pos_of(@2));
    }
    | expr NE expr {
        $$ = ast_binary(AST_NE, $1, $3, pos_of(@2));
    }
    | expr LT expr {
        $$ = ast_binary(AST_LT, $1, $3, pos_of(@2));
    }
    | expr LE expr {
        $$ = ast_binary(AST_LE, $1, $3, pos_of(@2));
    }
    | expr GT expr {
        $$ = ast_binary(AST_GT, $1, $3, pos_of(@2));
    }
    | expr GE expr {
        $$ = ast_binary(AST_GE, $1, $3, pos_of(@2));
    }
    | expr PLUS expr {
        $$ = ast_binary(AST_ADD, $1, $3, pos_of(@2));
    }
    | expr MINUS expr {
        $$ = ast_binary(AST_SUB, $1, $3, pos_of(@2));
    }
    | expr STAR expr {
        $$ = ast_binary(AST_MUL, $1, $3, pos_of(@2));
    }
    | expr SLASH expr {
        $$ = ast_binary(AST_DIV, $1, $3, pos_of(@2));
    }
    | MINUS expr %prec UMINUS {
        $$ = ast_unary(AST_NEG, $2, pos_of(@1));
    }
    | NOT expr {
        $$ = ast_unary(AST_NOT, $2, pos_of(@1));
    }
    | LPAREN expr RPAREN {
        $$ = $2;
    }
    | INT {
        $$ = ast_int($1, pos_of(@1));
    }
    | BOOL_LIT {
        $$ = ast_bool((int)$1, pos_of(@1));
    }
    | ID {
        $$ = ast_id($1, pos_of(@1));
        free($1);
    }
    | call {
        $$ = $1;
    }
    ;

call:
    ID LPAREN opt_arg RPAREN {
        $$ = ast_call($1, $3, pos_of(@1));
        free($1);
    }
    ;

opt_arg:
    /* empty */ {
        $$ = NULL;
    }
    | expr {
        $$ = $1;
    }
    ;

%%

void yyerror(const char *msg)
{
    tl_parse_errors++;
    fprintf(stderr, "syntax error @ %d:%d: %s\n",
            yylloc.first_line, yylloc.first_column, msg);
}
