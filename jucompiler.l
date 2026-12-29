%{
/*
 * Projeto de Compiladores realizado por:
 * - Eduardo Navega
 */

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "ast.h"
#include "y.tab.h"

int line = 1;
int col = 1;
int print_tokens = 0;
int lexical_only = 0;
int lexical_errors = 0;

int token_line = 1;
int token_col = 1;
char *token_text = "";
#define YY_USER_ACTION \
    token_line = line; token_col = col; token_text = yytext; \
    yylloc.first_line = line; yylloc.first_column = col; \
    yylloc.last_line = line; yylloc.last_column = col + yyleng - 1;

int start_line = 1;
int start_col = 1;
int str_error = 0;
static char *str_buf = NULL;
static size_t str_length = 0;
static size_t str_capacity = 0;

static char *semantic_text(const char *text) {
    return lexical_only ? NULL : save_lexeme(text);
}

static void append_string(const char *text, size_t length) {
    size_t needed = str_length + length + 1;
    if (needed > str_capacity) {
        size_t capacity = str_capacity ? str_capacity : 128;
        while (capacity < needed) capacity *= 2;
        char *buffer = realloc(str_buf, capacity);
        if (buffer == NULL) {
            fprintf(stderr, "Out of memory\n");
            exit(EXIT_FAILURE);
        }
        str_buf = buffer;
        str_capacity = capacity;
    }
    memcpy(str_buf + str_length, text, length);
    str_length += length;
    str_buf[str_length] = '\0';
}

void free_lexer_buffer(void) {
    free(str_buf);
    str_buf = NULL;
    str_length = str_capacity = 0;
}
%}

%option noinput nounput
%X COMMENT STR

digit_seq   [0-9]([0-9_]*[0-9])?
expo        [eE][+-]?{digit_seq}

%%

[ \t\f]+                    { col += yyleng; }
\n|\r\n|\r                  { line++; col = 1; }

"//"[^\n\r]* { col += yyleng; }
"/*"                        { BEGIN(COMMENT); start_line = line; start_col = col; col += yyleng; }
<COMMENT>"*/"               { BEGIN(INITIAL); col += yyleng; }
<COMMENT>\n|\r\n|\r         { line++; col = 1; }
<COMMENT><<EOF>>            { lexical_errors++; printf("Line %d, col %d: unterminated comment\n", start_line, start_col); BEGIN(INITIAL); }
<COMMENT>[^*\n\r]+          { col += yyleng; }
<COMMENT>"*"                { col += yyleng; }

\"                          { BEGIN(STR); start_line = line; start_col = col; str_error = 0; str_length = 0; append_string(yytext, yyleng); col += yyleng; }
<STR>\"                     { 
                              BEGIN(INITIAL);
                              append_string(yytext, yyleng);
                              col += yyleng; 
                              
                              if (str_error) {
                                  /* SE HOUVER ERRO LEXICAL, DESCARTA A STRING */
                              } else {
                                  if (print_tokens) printf("STRLIT(%s)\n", str_buf); 
                                  yylval.str = semantic_text(str_buf);
                                  yylloc.first_line = start_line;
                              yylloc.first_column = start_col;
                              token_line = start_line;
                                  token_col = start_col;
                                  token_text = str_buf;
                                  return STRLIT; 
                              }
                            }
<STR>\\[fnrt\\"]            { append_string(yytext, yyleng); col += yyleng; }
<STR>\\[^fnrt\\"\n\r]       { lexical_errors++; printf("Line %d, col %d: invalid escape sequence (%s)\n", line, col, yytext); str_error = 1; col += yyleng; }
<STR>\\                     { lexical_errors++; printf("Line %d, col %d: invalid escape sequence (\\)\n", line, col); str_error = 1; col += yyleng; }
<STR>\n|\r\n|\r             { lexical_errors++; printf("Line %d, col %d: unterminated string literal\n", start_line, start_col); line++; col = 1; BEGIN(INITIAL); }
<STR><<EOF>>                { lexical_errors++; printf("Line %d, col %d: unterminated string literal\n", start_line, start_col); BEGIN(INITIAL); }
<STR>.                      { append_string(yytext, yyleng); col += yyleng; }

<INITIAL><<EOF>>            { token_line = line; token_col = col; token_text = ""; yylloc.first_line = line; yylloc.first_column = col; return 0; }

"Integer"|"System"|"null"|"++"|"--"|"abstract"|"assert"|"break"|"byte"|"case"|"catch"|"char"|"const"|"continue"|"default"|"do"|"enum"|"extends"|"final"|"finally"|"float"|"for"|"goto"|"implements"|"import"|"instanceof"|"interface"|"long"|"native"|"new"|"package"|"private"|"protected"|"short"|"strictfp"|"super"|"switch"|"synchronized"|"this"|"throw"|"throws"|"transient"|"try"|"volatile" { 
                              if (print_tokens) printf("RESERVED(%s)\n", yytext); 
                              col += yyleng; 
                              yylval.str = semantic_text(yytext);
                              return RESERVED; 
                            }

"boolean"                   { if (print_tokens) printf("BOOL\n"); col += yyleng; return BOOL; }
"class"                     { if (print_tokens) printf("CLASS\n"); col += yyleng; return CLASS; }
"double"                    { if (print_tokens) printf("DOUBLE\n"); col += yyleng; return DOUBLE; }
"else"                      { if (print_tokens) printf("ELSE\n"); col += yyleng; return ELSE; }
"if"                        { if (print_tokens) printf("IF\n"); col += yyleng; return IF; }
"int"                       { if (print_tokens) printf("INT\n"); col += yyleng; return INT; }
"public"                    { if (print_tokens) printf("PUBLIC\n"); col += yyleng; return PUBLIC; }
"static"                    { if (print_tokens) printf("STATIC\n"); col += yyleng; return STATIC; }
"void"                      { if (print_tokens) printf("VOID\n"); col += yyleng; return VOID; }
"while"                     { if (print_tokens) printf("WHILE\n"); col += yyleng; return WHILE; }
"String"                    { if (print_tokens) printf("STRING\n"); col += yyleng; return STRING; }
"System.out.print"          { if (print_tokens) printf("PRINT\n"); col += yyleng; return PRINT; }
"Integer.parseInt"          { if (print_tokens) printf("PARSEINT\n"); col += yyleng; return PARSEINT; }
".length"                   { if (print_tokens) printf("DOTLENGTH\n"); col += yyleng; return DOTLENGTH; }
"return"                    { if (print_tokens) printf("RETURN\n"); col += yyleng; return RETURN; }

"&&"                        { if (print_tokens) printf("AND\n"); col += yyleng; return AND; }
"=="                        { if (print_tokens) printf("EQ\n"); col += yyleng; return EQ; }
"!="                        { if (print_tokens) printf("NE\n"); col += yyleng; return NE; }
"<="                        { if (print_tokens) printf("LE\n"); col += yyleng; return LE; }
">="                        { if (print_tokens) printf("GE\n"); col += yyleng; return GE; }
"<<"                        { if (print_tokens) printf("LSHIFT\n"); col += yyleng; return LSHIFT; }
">>"                        { if (print_tokens) printf("RSHIFT\n"); col += yyleng; return RSHIFT; }
"->"                        { if (print_tokens) printf("ARROW\n"); col += yyleng; return ARROW; }
"="                         { if (print_tokens) printf("ASSIGN\n"); col += yyleng; return ASSIGN; }
"*"                         { if (print_tokens) printf("STAR\n"); col += yyleng; return STAR; }
","                         { if (print_tokens) printf("COMMA\n"); col += yyleng; return COMMA; }
"/"                         { if (print_tokens) printf("DIV\n"); col += yyleng; return DIV; }
">"                         { if (print_tokens) printf("GT\n"); col += yyleng; return GT; }
"<"                         { if (print_tokens) printf("LT\n"); col += yyleng; return LT; }
"{"                         { if (print_tokens) printf("LBRACE\n"); col += yyleng; return LBRACE; }
"}"                         { if (print_tokens) printf("RBRACE\n"); col += yyleng; return RBRACE; }
"("                         { if (print_tokens) printf("LPAR\n"); col += yyleng; return LPAR; }
")"                         { if (print_tokens) printf("RPAR\n"); col += yyleng; return RPAR; }
"["                         { if (print_tokens) printf("LSQ\n"); col += yyleng; return LSQ; }
"]"                         { if (print_tokens) printf("RSQ\n"); col += yyleng; return RSQ; }
"-"                         { if (print_tokens) printf("MINUS\n"); col += yyleng; return MINUS; }
"+"                         { if (print_tokens) printf("PLUS\n"); col += yyleng; return PLUS; }
"%"                         { if (print_tokens) printf("MOD\n"); col += yyleng; return MOD; }
"!"                         { if (print_tokens) printf("NOT\n"); col += yyleng; return NOT; }
"||"                        { if (print_tokens) printf("OR\n"); col += yyleng; return OR; }
";"                         { if (print_tokens) printf("SEMICOLON\n"); col += yyleng; return SEMICOLON; }
"^"                         { if (print_tokens) printf("XOR\n"); col += yyleng; return XOR; }

"true"|"false"              { 
                              if (print_tokens) printf("BOOLLIT(%s)\n", yytext); 
                              col += yyleng; 
                              yylval.str = semantic_text(yytext);
                              return BOOLLIT; 
                            }
[A-Za-z_$][A-Za-z0-9_$]* { 
                              if (print_tokens) printf("IDENTIFIER(%s)\n", yytext); 
                              col += yyleng; 
                              yylval.str = semantic_text(yytext);
                              return IDENTIFIER; 
                            }

({digit_seq}"."{digit_seq}?{expo}?)|("."{digit_seq}{expo}?)|({digit_seq}{expo}) { 
                              if (print_tokens) printf("DECIMAL(%s)\n", yytext); 
                              col += yyleng; 
                              yylval.str = semantic_text(yytext);
                              return DECIMAL; 
                            }

0|[1-9]([0-9_]*[0-9])?      { 
                              if (print_tokens) printf("NATURAL(%s)\n", yytext); 
                              col += yyleng; 
                              yylval.str = semantic_text(yytext);
                              return NATURAL; 
                            }

.                           { lexical_errors++; printf("Line %d, col %d: illegal character (%s)\n", line, col, yytext); col += yyleng; }

%%

int yywrap() {
    return 1;
}
