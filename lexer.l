%option noyywrap nodefault noinput nounput yylineno

%{
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include "ast.h"
#include "parser.tab.h"

static int lex_line = 1;
static int lex_col = 1;
int tl_lex_errors = 0;

static void update_loc(void)
{
    yylloc.first_line = lex_line;
    yylloc.first_column = lex_col;
    lex_col += yyleng;
    yylloc.last_line = lex_line;
    yylloc.last_column = lex_col - 1;
}

void tl_lexer_reset(void)
{
    lex_line = 1;
    lex_col = 1;
    tl_lex_errors = 0;
}

%}

DIGIT   [0-9]
LETTER  [A-Za-z_]
ID      {LETTER}({LETTER}|{DIGIT})*
INT     {DIGIT}+
HSPACE  [ \t\r]+
COMMENT "//"[^\n]*

%%

"let"       { update_loc(); return LET; }
"if"        { update_loc(); return IF; }
"else"      { update_loc(); return ELSE; }
"while"     { update_loc(); return WHILE; }
"print"     { update_loc(); return PRINT; }
"true"      { update_loc(); yylval.ival = 1; return BOOL_LIT; }
"false"     { update_loc(); yylval.ival = 0; return BOOL_LIT; }

"=="        { update_loc(); return EQ; }
"!="        { update_loc(); return NE; }
"<="        { update_loc(); return LE; }
">="        { update_loc(); return GE; }
"&&"        { update_loc(); return AND; }
"||"        { update_loc(); return OR; }
"="         { update_loc(); return ASSIGN; }
"<"         { update_loc(); return LT; }
">"         { update_loc(); return GT; }
"!"         { update_loc(); return NOT; }

"+"         { update_loc(); return PLUS; }
"-"         { update_loc(); return MINUS; }
"*"         { update_loc(); return STAR; }
"/"         { update_loc(); return SLASH; }

"("         { update_loc(); return LPAREN; }
")"         { update_loc(); return RPAREN; }
"{"         { update_loc(); return LBRACE; }
"}"         { update_loc(); return RBRACE; }
";"         { update_loc(); return SEMI; }

{INT}       {
                update_loc();
                errno = 0;
                char *end = NULL;
                long val = strtol(yytext, &end, 10);
                if (errno == ERANGE || end == yytext) {
                    fprintf(stderr, "lexical error @ %d:%d: integer literal out of range '%s'\n",
                            yylloc.first_line, yylloc.first_column, yytext);
                    tl_lex_errors++;
                    val = 0;
                }
                yylval.ival = val;
                return INT;
            }

{ID}        {
                update_loc();
                yylval.sval = tl_strdup(yytext);
                return ID;
            }

{COMMENT}   { lex_col += yyleng; }
{HSPACE}    { lex_col += yyleng; }
\n          { lex_line += 1; lex_col = 1; }

.           {
                update_loc();
                fprintf(stderr, "lexical error @ %d:%d: unexpected character '%s'\n",
                            yylloc.first_line, yylloc.first_column, yytext);
                tl_lex_errors++;
            }

%%
