#ifndef SEMANTICS_H
#define SEMANTICS_H

#include "ast.h"

/* Estrutura para um símbolo (variável ou método) */
typedef struct _symbol {
    char *name;
    char *type;
    char *params;    /* Ex: "(int,double)" para métodos, NULL para variáveis */
    int is_param;    /* 1 se for um parâmetro de método, 0 caso contrário */
    struct _symbol *next;
} symbol;

/* Estrutura para uma tabela de símbolos */
typedef struct _table {
    char *name;      /* Ex: "Class Factorial" ou "Method factorial(int)" */
    symbol *first;
    struct _table *next;
} table;

extern table *global_table;
extern int semantic_errors;

/* Funções para manipular as tabelas */
void build_symbol_table(node *root);
int insert_symbol(table *t, char *name, char *type, char *params, int is_param, node *n);
symbol *search_symbol(table *local_t, char *name);
table *create_table(char *name);
void print_tables(void);
void annotate_ast(node *current, table *local_t);
void free_symbol_tables(void);

#endif
