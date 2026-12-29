%{
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ast.h"
#include "semantics.h"
#include "codegen.h"

extern int token_line, token_col, lexical_errors;
extern char *token_text;
extern int yylex_destroy(void);
extern void free_lexer_buffer(void);
extern int yylex();
void yyerror(const char *s);
node *root = NULL;
int syntax_errors = 0;
%}

%locations

%union {
    char* str;
    struct node* node_ptr;
}

%token BOOL CLASS DOUBLE ELSE IF INT PUBLIC STATIC VOID WHILE STRING
%token PRINT PARSEINT DOTLENGTH RETURN
%token AND OR XOR LSHIFT RSHIFT EQ GE GT LE LT NE
%token ASSIGN STAR COMMA DIV LBRACE RBRACE LPAR RPAR LSQ RSQ MINUS PLUS MOD NOT ARROW SEMICOLON
%token <str> IDENTIFIER NATURAL DECIMAL STRLIT BOOLLIT RESERVED

%type <node_ptr> Program ProgramBody MethodDecl FieldDecl Type
%type <node_ptr> MethodHeader FormalParamsOptional FormalParams MethodBody MethodBodyContent
%type <node_ptr> VarDecl Statement ExprOptional ExprOrString Expr OpExpr
%type <node_ptr> MethodInvocation ArgsOptional Args Assignment ParseArgs IdList
%type <node_ptr> StatementList

%right ASSIGN
%left OR
%left AND
%left XOR
%left EQ NE
%left LT LE GT GE
%left LSHIFT RSHIFT
%left PLUS MINUS
%left STAR DIV MOD
%right NOT UNARY 

%nonassoc LOWER_THAN_ELSE
%nonassoc ELSE

%%

Program: CLASS IDENTIFIER LBRACE ProgramBody RBRACE 
    { 
        root = create_node("Program", NULL);
        node *id = create_node("Identifier", $2);
        id->line = @2.first_line; id->col = @2.first_column;
        add_child(root, id);
        add_child(root, $4);
        $$= root;
    }
    ;

ProgramBody: /* vazio */ {$$= NULL;}
    | ProgramBody MethodDecl { if($1 == NULL)$$= $2; else { add_sibling($1, $2);$$= $1;} }
    | ProgramBody FieldDecl  { if($1 == NULL)$$= $2; else { add_sibling($1, $2);$$= $1;} }
    | ProgramBody SEMICOLON  {$$= $1; }
    ;

FieldDecl: PUBLIC STATIC Type IDENTIFIER IdList SEMICOLON 
    {
        node* first = create_node("FieldDecl", NULL);
        add_child(first, create_node($3->type, NULL));
        node *id = create_node("Identifier", $4);
        id->line = @4.first_line; id->col = @4.first_column;
        add_child(first, id);

        node* curr = first;
        node* ids = $5;
        while(ids != NULL) {
            node* next_decl = create_node("FieldDecl", NULL);
            add_child(next_decl, create_node($3->type, NULL));
            node *nid = create_node("Identifier", ids->value);
            nid->line = ids->line; nid->col = ids->col;
            add_child(next_decl, nid);
            curr->next = next_decl;
            curr = next_decl;
            ids = ids->next;
        }
        $$ = first;
    }
    | error SEMICOLON { $$= NULL; }
    ;

IdList: /* vazio */ {$$= NULL;}
    | IdList COMMA IDENTIFIER 
    { 
        node* new_id = create_node("Identifier", $3);
        new_id->line = @3.first_line; new_id->col = @3.first_column;
        if ($1 == NULL)$$= new_id; 
        else { add_sibling($1, new_id);$$= $1; }
    }
    ;

Type: BOOL {$$= create_node("Bool", NULL); }
    | INT  {$$= create_node("Int", NULL); }
    | DOUBLE {$$= create_node("Double", NULL); }
    ;

MethodDecl: PUBLIC STATIC MethodHeader MethodBody 
    {
        $$ = create_node("MethodDecl", NULL);
        add_child($$, $3);
        add_child($$, $4);
    }
    ;

MethodHeader: Type IDENTIFIER LPAR FormalParamsOptional RPAR 
    {
        $$= create_node("MethodHeader", NULL);
        add_child($$, $1);
        node *id = create_node("Identifier", $2);
        id->line = @2.first_line; id->col = @2.first_column;
        add_child($$, id);
        node* params = create_node("MethodParams", NULL);
        add_child(params, $4);
        add_child($$, params);
    }
    | VOID IDENTIFIER LPAR FormalParamsOptional RPAR 
    {
        $$= create_node("MethodHeader", NULL);
        add_child($$, create_node("Void", NULL));
        node *id = create_node("Identifier", $2);
        id->line = @2.first_line; id->col = @2.first_column;
        add_child($$, id);
        node* params = create_node("MethodParams", NULL);
        add_child(params, $4);
        add_child($$, params);
    }
    ;

FormalParamsOptional: /* vazio */ {$$= NULL; }
    | FormalParams {$$= $1; }
    | STRING LSQ RSQ IDENTIFIER 
        {
            $$= create_node("ParamDecl", NULL);
            add_child($$, create_node("StringArray", NULL));
            node *id = create_node("Identifier", $4);
            id->line = @4.first_line; id->col = @4.first_column;
            add_child($$, id);
        }
    ;

FormalParams: Type IDENTIFIER 
    {
        $$= create_node("ParamDecl", NULL); 
        add_child($$, $1);
        node *id = create_node("Identifier", $2);
        id->line = @2.first_line; id->col = @2.first_column;
        add_child($$, id); 
    }
    | FormalParams COMMA Type IDENTIFIER 
    { 
        node* next_p = create_node("ParamDecl", NULL);
        add_child(next_p, $3);
        node *id = create_node("Identifier", $4);
        id->line = @4.first_line; id->col = @4.first_column;
        add_child(next_p, id);
        add_sibling($1, next_p);
        $$ = $1;
    }
    ;

MethodBody: LBRACE MethodBodyContent RBRACE 
    {
        $$= create_node("MethodBody", NULL);
        add_child($$, $2);
    }
    ;

MethodBodyContent: /* vazio */ { $$= NULL; }
    | MethodBodyContent Statement { if($1 == NULL)$$ = $2; else { add_sibling($1, $2); $$= $1; } }
    | MethodBodyContent VarDecl   { if($1 == NULL)$$ = $2; else { add_sibling($1, $2); $$ = $1;} }
    ;

VarDecl: Type IDENTIFIER IdList SEMICOLON 
    {
        node* first = create_node("VarDecl", NULL);
        add_child(first, create_node($1->type, NULL));
        node *id = create_node("Identifier", $2);
        id->line = @2.first_line; id->col = @2.first_column;
        add_child(first, id);

        node* curr = first;
        node* ids = $3;
        while(ids != NULL) {
            node* next_decl = create_node("VarDecl", NULL);
            add_child(next_decl, create_node($1->type, NULL));
            node *nid = create_node("Identifier", ids->value);
            nid->line = ids->line; nid->col = ids->col;
            add_child(next_decl, nid);
            curr->next = next_decl;
            curr = next_decl;
            ids = ids->next;
        }
        $$= first;
    }
    ;

Statement: LBRACE StatementList RBRACE
    {
        if ($2 == NULL) $$ = NULL;
        else if ($2->next == NULL) $$ = $2;
        else {
            $$ = create_node("Block", NULL);
            add_child($$, $2);
        }
    }
    | IF LPAR Expr RPAR Statement %prec LOWER_THAN_ELSE 
    {
        $$= create_node("If", NULL);
        add_child($$, $3);
        if ($5 == NULL) add_child($$, create_node("Block", NULL));
        else add_child($$, $5);
        add_child($$, create_node("Block", NULL));
    }
    | IF LPAR Expr RPAR Statement ELSE Statement 
    {
        $$= create_node("If", NULL);
        add_child($$, $3);
        if ($5 == NULL) add_child($$, create_node("Block", NULL));
        else add_child($$, $5);
        if ($7 == NULL) add_child($$, create_node("Block", NULL));
        else add_child($$, $7);
    }
    | WHILE LPAR Expr RPAR Statement 
    {
        $$= create_node("While", NULL);
        add_child($$, $3);
        if ($5 == NULL) add_child($$, create_node("Block", NULL));
        else add_child($$, $5);
    }
    | RETURN ExprOptional SEMICOLON 
    {
        $$= create_node("Return", NULL);
        $$->line = @1.first_line; $$->col = @1.first_column;
        add_child($$, $2);
    }
    | MethodInvocation SEMICOLON {$$= $1; }
    | Assignment SEMICOLON {$$ = $1;}
    | ParseArgs SEMICOLON { $$= $1; }
    | PRINT LPAR ExprOrString RPAR SEMICOLON 
    {
        $$ = create_node("Print", NULL);
        $$->line = @1.first_line; $$->col = @1.first_column;
        add_child($$, $3);
    }
    | SEMICOLON {$$ = NULL; }
    | error SEMICOLON { $$= NULL; }
    ;

StatementList: /* vazio */ { $$ = NULL; }
    | StatementList Statement
    {
        if ($1 == NULL) $$ = $2;
        else { add_sibling($1, $2); $$ = $1; }
    }
    ;

ExprOptional: /* vazio */ { $$= NULL; } 
    | Expr {$$ = $1; }
    ;

ExprOrString: Expr { $$= $1; } 
    | STRLIT {$$= create_node("StrLit", $1); $$->line = @1.first_line; $$->col = @1.first_column;}
    ;

MethodInvocation: IDENTIFIER LPAR ArgsOptional RPAR 
    {
        $$= create_node("Call", NULL);
        node *id = create_node("Identifier", $1);
        id->line = @1.first_line; id->col = @1.first_column;
        add_child($$, id);
        add_child($$, $3);
    }
    | IDENTIFIER LPAR error RPAR { $$ = NULL; }
    ;

ArgsOptional: /* vazio */ { $$ = NULL; }
    | Args { $$ = $1; }
    ;

Args: Expr { $$ = $1; }
    | Args COMMA Expr
    {
        if ($1 == NULL) $$ = $3;
        else { add_sibling($1, $3); $$ = $1; }
    }
    ;

Assignment: IDENTIFIER ASSIGN Expr 
    {
        $$= create_node("Assign", NULL);
        $$->line = @2.first_line; $$->col = @2.first_column;
        node *id = create_node("Identifier", $1);
        id->line = @1.first_line; id->col = @1.first_column;
        add_child($$, id);
        add_child($$, $3);
    }
    ;

ParseArgs: PARSEINT LPAR IDENTIFIER LSQ Expr RSQ RPAR 
    {
        $$= create_node("ParseArgs", NULL);
        $$->line = @1.first_line; $$->col = @1.first_column;
        node *id = create_node("Identifier", $3);
        id->line = @3.first_line; id->col = @3.first_column;
        add_child($$, id);
        add_child($$, $5);
    }
    | PARSEINT LPAR error RPAR {$$= NULL;}
    ;

Expr: OpExpr { $$ = $1; }
    | Assignment { $$ = $1; }
    ;

OpExpr: OpExpr PLUS OpExpr  {$$= create_node("Add", NULL); $$->line = @2.first_line; $$->col = @2.first_column; add_child($$, $1); add_child($$, $3); }
    | OpExpr MINUS OpExpr { $$= create_node("Sub", NULL); $$->line = @2.first_line; $$->col = @2.first_column; add_child($$, $1); add_child($$, $3); }
    | OpExpr STAR OpExpr  {$$= create_node("Mul", NULL); $$->line = @2.first_line; $$->col = @2.first_column; add_child($$, $1); add_child($$, $3); }
    | OpExpr DIV OpExpr   { $$= create_node("Div", NULL); $$->line = @2.first_line; $$->col = @2.first_column; add_child($$, $1); add_child($$, $3); }
    | OpExpr MOD OpExpr   {$$ = create_node("Mod", NULL); $$->line = @2.first_line; $$->col = @2.first_column; add_child($$, $1); add_child($$, $3); }
    | OpExpr AND OpExpr   { $$= create_node("And", NULL); $$->line = @2.first_line; $$->col = @2.first_column; add_child($$, $1); add_child($$, $3); }
    | OpExpr OR OpExpr    {$$ = create_node("Or", NULL); $$->line = @2.first_line; $$->col = @2.first_column; add_child($$, $1); add_child($$, $3); }
    | OpExpr XOR OpExpr   { $$= create_node("Xor", NULL); $$->line = @2.first_line; $$->col = @2.first_column; add_child($$, $1); add_child($$, $3); }
    | OpExpr LSHIFT OpExpr {$$ = create_node("Lshift", NULL); $$->line = @2.first_line; $$->col = @2.first_column; add_child($$, $1); add_child($$, $3); }
    | OpExpr RSHIFT OpExpr { $$= create_node("Rshift", NULL); $$->line = @2.first_line; $$->col = @2.first_column; add_child($$, $1); add_child($$, $3); }
    | OpExpr EQ OpExpr    {$$ = create_node("Eq", NULL); $$->line = @2.first_line; $$->col = @2.first_column; add_child($$, $1); add_child($$, $3); }
    | OpExpr GE OpExpr    { $$= create_node("Ge", NULL); $$->line = @2.first_line; $$->col = @2.first_column; add_child($$, $1); add_child($$, $3); }
    | OpExpr GT OpExpr    {$$ = create_node("Gt", NULL); $$->line = @2.first_line; $$->col = @2.first_column; add_child($$, $1); add_child($$, $3); }
    | OpExpr LE OpExpr    { $$= create_node("Le", NULL); $$->line = @2.first_line; $$->col = @2.first_column; add_child($$, $1); add_child($$, $3); }
    | OpExpr LT OpExpr    {$$ = create_node("Lt", NULL); $$->line = @2.first_line; $$->col = @2.first_column; add_child($$, $1); add_child($$, $3); }
    | OpExpr NE OpExpr    { $$= create_node("Ne", NULL); $$->line = @2.first_line; $$->col = @2.first_column; add_child($$, $1); add_child($$, $3); }
    | MINUS OpExpr %prec UNARY {$$ = create_node("Minus", NULL); add_child($$, $2); $$->line = @1.first_line; $$->col = @1.first_column; }
    | PLUS OpExpr %prec UNARY  {$$ = create_node("Plus", NULL); add_child($$, $2); $$->line = @1.first_line; $$->col = @1.first_column; }
    | NOT OpExpr        {$$ = create_node("Not", NULL); add_child($$, $2); $$->line = @1.first_line; $$->col = @1.first_column; }
    | LPAR Expr RPAR  {$$ = $2; } 
    | LPAR error RPAR { $$= NULL;}
    | MethodInvocation {$$ = $1; }
    | ParseArgs        {$$ = $1; }
    | IDENTIFIER       { $$= create_node("Identifier", $1); $$->line = @1.first_line; $$->col = @1.first_column; }
    | IDENTIFIER DOTLENGTH {$$ = create_node("Length", NULL); $$->line = @2.first_line; $$->col = @2.first_column; node *id = create_node("Identifier", $1); id->line = @1.first_line; id->col = @1.first_column; add_child($$, id); }
    | NATURAL          {$$ = create_node("Natural", $1); $$->line = @1.first_line; $$->col = @1.first_column; }
    | DECIMAL          { $$= create_node("Decimal", $1); $$->line = @1.first_line; $$->col = @1.first_column; }
    | BOOLLIT          { $$= create_node("BoolLit", $1); $$->line = @1.first_line; $$->col = @1.first_column; }
    ;
%%

void yyerror(const char *s) {
    (void)s;
    syntax_errors++;
    printf("Line %d, col %d: syntax error: %s\n", token_line, token_col, token_text);
}

int main(int argc, char *argv[]) {
    int opt_l = 0, opt_e1 = 0, opt_t = 0, opt_e2 = 0, opt_s = 0;
    if (argc > 1) {
        if (strcmp(argv[1], "-l") == 0) opt_l = 1;
        else if (strcmp(argv[1], "-e1") == 0) opt_e1 = 1;
        else if (strcmp(argv[1], "-t") == 0) opt_t = 1;
        else if (strcmp(argv[1], "-e2") == 0) opt_e2 = 1;
        else if (strcmp(argv[1], "-s") == 0) opt_s = 1;
        /* -e3 e a ausência de opções fazem análise semântica sem tabelas. */
    }

    if (opt_l || opt_e1) {
        extern int print_tokens, lexical_only;
        print_tokens = opt_l;
        lexical_only = 1;
        while (yylex());
    } else {
        yyparse();
        if (syntax_errors == 0) {
            if (opt_t) print_tree(root, 0);
            else if (!opt_e2 && lexical_errors == 0) {
                build_symbol_table(root);
                annotate_ast(root, NULL);
                if (opt_s) {
                    print_tables();
                    print_tree(root, 0);
                } else if (argc == 1 && semantic_errors == 0) {
                    codegen_program(root);
                }
            }
        }
    }
    free_symbol_tables();
    free_ast_allocations();
    free_lexer_buffer();
    yylex_destroy();
    return 0;
}
