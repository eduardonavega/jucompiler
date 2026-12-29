#ifndef AST_H
#define AST_H

struct _table;

typedef struct node {
    char *type;             
    char *value;           
    char *anotated_type;    /* Tipo semântico da expressão, ou NULL. */
    int line, col;         /* Posição do token que originou o nó. */
    struct _table *method_table; /* Âmbito de um método aceite. */
    struct node *child;     
    struct node *next;     
    struct node *allocation_next; 
} node;

node *create_node(char *type, char *value);
void add_child(node *parent, node *child);
void add_sibling(node *first, node *sibling);
void print_tree(node *current, int level);
char *save_lexeme(const char *text);
void free_ast_allocations(void);

#endif
