
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ast.h"

typedef struct lexeme_allocation {
    char *text;
    struct lexeme_allocation *next;
} lexeme_allocation;

static node *allocated_nodes = NULL;
static lexeme_allocation *allocated_lexemes = NULL;

static void *checked_malloc(size_t size) {
    void *memory = malloc(size);
    if (memory == NULL) {
        fprintf(stderr, "Out of memory\n");
        exit(EXIT_FAILURE);
    }
    return memory;
}

static char *copy_text(const char *text) {
    char *copy = checked_malloc(strlen(text) + 1);
    strcpy(copy, text);
    return copy;
}

char *save_lexeme(const char *text) {
    lexeme_allocation *allocation = checked_malloc(sizeof(*allocation));
    allocation->text = copy_text(text);
    allocation->next = allocated_lexemes;
    allocated_lexemes = allocation;
    return allocation->text;
}

node *create_node(char *type, char *value) {
    node *new = checked_malloc(sizeof(node));
    new->type = type;
    new->value = value ? copy_text(value) : NULL;
    new->anotated_type = NULL;
    new->line = new->col = 0;
    new->method_table = NULL;
    new->child = NULL;
    new->next = NULL;
    new->allocation_next = allocated_nodes;
    allocated_nodes = new;
    return new;
}

void add_child(node *parent, node *child) {
    if (!parent || !child) return;
    if (!parent->child) {
        parent->child = child;
    } else {
        add_sibling(parent->child, child);
    }
}

void add_sibling(node *first, node *sibling) {
    if (!first || !sibling) return;
    node *temp = first;
    while (temp->next != NULL) {
        temp = temp->next;
    }
    temp->next = sibling;
}

void print_tree(node *current, int level) {
    for (; current != NULL; current = current->next) {
        for (int i = 0; i < level; i++) printf("..");
        if (current->value) printf("%s(%s)", current->type, current->value);
        else printf("%s", current->type);
        if (current->anotated_type) printf(" - %s", current->anotated_type);
        printf("\n");
        print_tree(current->child, level + 1);
    }
}

void free_ast_allocations(void) {
    while (allocated_nodes != NULL) {
        node *next = allocated_nodes->allocation_next;
        free(allocated_nodes->anotated_type);
        free(allocated_nodes->value);
        free(allocated_nodes);
        allocated_nodes = next;
    }
    while (allocated_lexemes != NULL) {
        lexeme_allocation *next = allocated_lexemes->next;
        free(allocated_lexemes->text);
        free(allocated_lexemes);
        allocated_lexemes = next;
    }
}
