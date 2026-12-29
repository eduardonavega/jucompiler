#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdarg.h>
#include "semantics.h"

#define SAFE_STR(x) ((x) ? (x) : "")

table *global_table = NULL;
int semantic_errors = 0;

/* Preserva os diagnósticos da meta 3 e conta os erros para bloquear codegen. */
static void semantic_error(const char *format, ...) {
    va_list arguments;
    semantic_errors++;
    va_start(arguments, format);
    vprintf(format, arguments);
    va_end(arguments);
}

/* Tipos usados nas tabelas e nas anotações, a partir da categoria da AST. */
static const char *type_name(node *type_node) {
    if (!type_node) return "undef";
    if (strcmp(type_node->type, "Int") == 0) return "int";
    if (strcmp(type_node->type, "Double") == 0) return "double";
    if (strcmp(type_node->type, "Bool") == 0) return "boolean";
    if (strcmp(type_node->type, "Void") == 0) return "void";
    if (strcmp(type_node->type, "StringArray") == 0) return "String[]";
    return "undef";
}

/* Lista de parâmetros formais ou de argumentos reais, sem limite artificial. */
static char *parameter_types(node *first, int declarations) {
    size_t size = 3; /* '(', ')' e terminador. */
    node *p;
    for (p = first; p; p = p->next) {
        const char *type = declarations ? type_name(p->child) :
                           (p->anotated_type ? p->anotated_type : "undef");
        size += strlen(type) + (p->next != NULL);
    }
    char *result = malloc(size);
    if (!result) { fprintf(stderr, "Out of memory\n"); exit(EXIT_FAILURE); }
    strcpy(result, "(");
    for (p = first; p; p = p->next) {
        const char *type = declarations ? type_name(p->child) :
                           (p->anotated_type ? p->anotated_type : "undef");
        strcat(result, type);
        if (p->next) strcat(result, ",");
    }
    strcat(result, ")");
    return result;
}

static void free_table(table *t) {
    symbol *s = t->first;
    while (s) {
        symbol *next = s->next;
        free(s->name); free(s->type); free(s->params); free(s);
        s = next;
    }
    free(t->name);
    free(t);
}

void free_symbol_tables(void) {
    while (global_table) {
        table *next = global_table->next;
        free_table(global_table);
        global_table = next;
    }
}

int get_err_line(node *n) {
    if (!n) return 0;
    if (n->line != 0) return n->line;
    return get_err_line(n->child);
}

int get_err_col(node *n) {
    if (!n) return 0;
    if (n->col != 0) return n->col;
    return get_err_col(n->child);
}

table *create_table(char *name) {
    table *new_table = (table *)malloc(sizeof(table));
    new_table->name = strdup(SAFE_STR(name));
    new_table->first = NULL;
    new_table->next = NULL;
    return new_table;
}

int insert_symbol(table *t, char *name, char *type, char *params, int is_param, node *n) {
    if (t == NULL || name == NULL) return 0;
    if (strcmp(name, "_") == 0) {
        if (n != NULL) semantic_error("Line %d, col %d: Symbol _ is reserved\n", get_err_line(n), get_err_col(n));
        return 0;
    }
    if (strcmp(name, "return") != 0) {
        symbol *curr = t->first;
        while (curr != NULL) {
            if (strcmp(curr->name, name) == 0) {
                int conflict = 0;
                if (curr->params != NULL && params != NULL) {
                    if (strcmp(curr->params, params) == 0) conflict = 1;
                } else if (curr->params == NULL && params == NULL) {
                    conflict = 1;
                }
                if (conflict) {
                    if (n != NULL) {
                        if (params) semantic_error("Line %d, col %d: Symbol %s%s already defined\n", get_err_line(n), get_err_col(n), name, params);
                        else semantic_error("Line %d, col %d: Symbol %s already defined\n", get_err_line(n), get_err_col(n), name);
                    }
                    return 0; 
                }
            }
            curr = curr->next;
        }
    }
    symbol *new_sym = (symbol *)malloc(sizeof(symbol));
    new_sym->name = strdup(name);
    new_sym->type = strdup(SAFE_STR(type));
    new_sym->params = params ? strdup(params) : NULL;
    new_sym->is_param = is_param;
    new_sym->next = NULL;
    if (t->first == NULL) t->first = new_sym;
    else {
        symbol *curr = t->first;
        while (curr->next != NULL) curr = curr->next;
        curr->next = new_sym;
    }
    return 1; 
}

symbol *search_symbol(table *local_t, char *name) {
    if (!name) return NULL;
    if (local_t != NULL) {
        symbol *curr = local_t->first;
        while (curr != NULL) {
            if (curr->name && strcmp(curr->name, name) == 0 && curr->params == NULL) return curr;
            curr = curr->next;
        }
    }
    if (global_table != NULL) {
        symbol *curr = global_table->first;
        while (curr != NULL) {
            if (curr->name && strcmp(curr->name, name) == 0 && curr->params == NULL) return curr;
            curr = curr->next;
        }
    }
    return NULL;
}

symbol *search_method(char *name, char *params) {
    if (!name || !params) return NULL;
    if (global_table != NULL) {
        symbol *curr = global_table->first;
        while (curr != NULL) {
            if (curr->params != NULL && curr->name && strcmp(curr->name, name) == 0 && strcmp(curr->params, params) == 0) {
                return curr;
            }
            curr = curr->next;
        }
    }
    return NULL;
}

/* Comparar assinaturas por partes; só int -> double permite promoção. */
int is_compatible(const char *expected, const char *actual) {
    if (!expected || !actual) return 0;
    const char *e = expected + 1, *a = actual + 1;
    while (*e != ')' && *a != ')') {
        size_t ne = strcspn(e, ",)"), na = strcspn(a, ",)");
        int equal = ne == na && strncmp(e, a, ne) == 0;
        int promote = ne == 6 && strncmp(e, "double", 6) == 0 &&
                      na == 3 && strncmp(a, "int", 3) == 0;
        if (!equal && !promote) return 0;
        e += ne; a += na;
        if ((*e == ',') != (*a == ',')) return 0;
        if (*e == ',') { e++; a++; }
    }
    return *e == ')' && *a == ')';
}

int is_out_of_bounds_int(const char *val) {
    const char *limit = "2147483647";
    size_t digits = 0;
    int comparison = 0;
    for (const char *p = val; *p; p++) {
        if (*p == '_') continue;
        if (digits < 10 && comparison == 0)
            comparison = (unsigned char)*p - (unsigned char)limit[digits];
        digits++;
    }
    return digits > 10 || (digits == 10 && comparison > 0);
}

int is_out_of_bounds_double(const char *val) {
    char *clean = malloc(strlen(val) + 1);
    if (!clean) { fprintf(stderr, "Out of memory\n"); exit(EXIT_FAILURE); }
    size_t j = 0;
    int nonzero_significand = 0, in_exponent = 0;
    for (const char *p = val; *p; p++) {
        if (*p == '_') continue;
        clean[j++] = *p;
        if (*p == 'e' || *p == 'E') in_exponent = 1;
        if (!in_exponent && *p >= '1' && *p <= '9') nonzero_significand = 1;
    }
    clean[j] = '\0';
    double value = strtod(clean, NULL);
    /* Subnormais não nulos são válidos; zero com expoente não é underflow. */
    int invalid = isinf(value) || (value == 0.0 && nonzero_significand);
    free(clean);
    return invalid;
}

/* Primeiro registar todos os campos e assinaturas: permite chamadas futuras. */
void build_symbol_table(node *root) {
    if (!root || !root->child) return;
    node *class_id = root->child;
    char *name = malloc(strlen(class_id->value) + 7);
    sprintf(name, "Class %s", class_id->value);
    global_table = create_table(name);
    free(name);
    table *tail = global_table;

    for (node *decl = class_id->next; decl; decl = decl->next) {
        if (strcmp(decl->type, "FieldDecl") == 0) {
            node *type = decl->child, *id = type->next;
            insert_symbol(global_table, id->value, (char *)type_name(type), NULL, 0, id);
        } else if (strcmp(decl->type, "MethodDecl") == 0) {
            node *header = decl->child;
            node *type = header->child, *id = type->next, *params = id->next;
            char *signature = parameter_types(params->child, 1);
            char *name = malloc(strlen(id->value) + strlen(signature) + 8);
            sprintf(name, "Method %s%s", id->value, signature);
            table *local = create_table(name);
            free(name);
            insert_symbol(local, "return", (char *)type_name(type), NULL, 0, NULL);
            for (node *p = params->child; p; p = p->next) {
                node *p_type = p->child, *p_id = p_type->next;
                insert_symbol(local, p_id->value, (char *)type_name(p_type), NULL, 1, p_id);
            }
            if (insert_symbol(global_table, id->value, (char *)type_name(type), signature, 0, id)) {
                tail->next = local;
                tail = local;
                decl->method_table = local;
            } else {
                free_table(local);
            }
            free(signature);
        }
    }
}

void print_tables(void) {
    table *t = global_table;
    while (t != NULL) {
        printf("===== %s Symbol Table =====\n", t->name);
        symbol *s = t->first;
        while (s != NULL) {
            if (s->params != NULL) printf("%s\t%s\t%s\n", SAFE_STR(s->name), s->params, SAFE_STR(s->type));
            else {
                printf("%s\t\t%s", SAFE_STR(s->name), SAFE_STR(s->type));
                if (s->is_param) printf("\tparam");
                printf("\n");
            }
            s = s->next;
        }
        printf("\n"); t = t->next;
    }
}

void annotate_ast(node *current, table *local_t) {
    if (current == NULL) return;
    if (strcmp(current->type, "MethodDecl") == 0) {
        /* Não analisar o corpo de uma declaração de método rejeitada. */
        if (!current->method_table) return;
        local_t = current->method_table;
    }
    int is_first = 1; node *child = current->child;
    while (child != NULL) {
        int skip = 0;
        if (strcmp(current->type, "Program") == 0 && strcmp(child->type, "Identifier") == 0) skip = 1;
        if (strcmp(current->type, "MethodHeader") == 0 && strcmp(child->type, "Identifier") == 0) skip = 1;
        if (strcmp(current->type, "FieldDecl") == 0 && strcmp(child->type, "Identifier") == 0) skip = 1;
        if (strcmp(current->type, "VarDecl") == 0 && strcmp(child->type, "Identifier") == 0) skip = 1;
        if (strcmp(current->type, "ParamDecl") == 0 && strcmp(child->type, "Identifier") == 0) skip = 1;
        if (strcmp(current->type, "Call") == 0 && strcmp(child->type, "Identifier") == 0 && is_first) skip = 1;
        if (!skip) annotate_ast(child, local_t);
        is_first = 0; child = child->next;
    }
    if (strcmp(current->type, "VarDecl") == 0) {
        node *type_node = current->child; node *id_node = type_node ? type_node->next : NULL;
        if (type_node && id_node && local_t) {
            char *type_str = "";
            if (strcmp(type_node->type, "Int") == 0) type_str = "int";
            else if (strcmp(type_node->type, "Bool") == 0) type_str = "boolean";
            else if (strcmp(type_node->type, "Double") == 0) type_str = "double";
            insert_symbol(local_t, SAFE_STR(id_node->value), type_str, NULL, 0, id_node);
        }
    }
    else if (strcmp(current->type, "Natural") == 0) {
        if (is_out_of_bounds_int(SAFE_STR(current->value))) semantic_error("Line %d, col %d: Number %s out of bounds\n", get_err_line(current), get_err_col(current), SAFE_STR(current->value));
        current->anotated_type = strdup("int");
    }
    else if (strcmp(current->type, "Decimal") == 0) {
        if (is_out_of_bounds_double(SAFE_STR(current->value))) semantic_error("Line %d, col %d: Number %s out of bounds\n", get_err_line(current), get_err_col(current), SAFE_STR(current->value));
        current->anotated_type = strdup("double");
    }
    else if (strcmp(current->type, "BoolLit") == 0) current->anotated_type = strdup("boolean");
    else if (strcmp(current->type, "StrLit") == 0) current->anotated_type = strdup("String");
    else if (strcmp(current->type, "Identifier") == 0) {
        if (strcmp(SAFE_STR(current->value), "_") == 0) {
            semantic_error("Line %d, col %d: Symbol _ is reserved\n", get_err_line(current), get_err_col(current));
            current->anotated_type = strdup("undef");
        } else {
            symbol *sym = search_symbol(local_t, current->value);
            if (sym != NULL) current->anotated_type = strdup(sym->type);
            else { semantic_error("Line %d, col %d: Cannot find symbol %s\n", get_err_line(current), get_err_col(current), SAFE_STR(current->value)); current->anotated_type = strdup("undef"); }
        }
    }
    else if (strcmp(current->type, "Call") == 0) {
        node *id_node = current->child; if (!id_node) { current->anotated_type = strdup("undef"); return; }
        char *params_str = parameter_types(id_node->next, 0);
        symbol *sym = search_method(id_node->value, params_str);
        if (sym == NULL && global_table != NULL) {
            symbol *curr = global_table->first; symbol *best_match = NULL; int count = 0;
            while (curr != NULL) {
                if (curr->params != NULL && curr->name && strcmp(curr->name, id_node->value) == 0) {
                    if (is_compatible(curr->params, params_str)) { best_match = curr; count++; }
                }
                curr = curr->next;
            }
            if (count == 1) sym = best_match; 
            else if (count > 1) { semantic_error("Line %d, col %d: Reference to method %s%s is ambiguous\n", get_err_line(id_node), get_err_col(id_node), SAFE_STR(id_node->value), params_str); id_node->anotated_type = strdup("undef"); current->anotated_type = strdup("undef"); free(params_str); return; }
        }
        if (sym != NULL) { id_node->anotated_type = strdup(sym->params); current->anotated_type = strdup(sym->type); }
        else { semantic_error("Line %d, col %d: Cannot find symbol %s%s\n", get_err_line(id_node), get_err_col(id_node), SAFE_STR(id_node->value), params_str); id_node->anotated_type = strdup("undef"); current->anotated_type = strdup("undef"); }
        free(params_str);
    }
    else if (strcmp(current->type, "Add") == 0 || strcmp(current->type, "Sub") == 0 || strcmp(current->type, "Mul") == 0 || strcmp(current->type, "Div") == 0 || strcmp(current->type, "Mod") == 0) {
        node *left = current->child; node *right = left ? left->next : NULL;
        char *t1 = (left && left->anotated_type) ? left->anotated_type : "undef";
        char *t2 = (right && right->anotated_type) ? right->anotated_type : "undef";
        if ((strcmp(t1, "int") == 0 || strcmp(t1, "double") == 0) && (strcmp(t2, "int") == 0 || strcmp(t2, "double") == 0)) {
            if (strcmp(t1, "double") == 0 || strcmp(t2, "double") == 0) current->anotated_type = strdup("double");
            else current->anotated_type = strdup("int");
        } else {
            char *op = (strcmp(current->type, "Add") == 0) ? "+" : (strcmp(current->type, "Sub") == 0) ? "-" : (strcmp(current->type, "Mul") == 0) ? "*" : (strcmp(current->type, "Div") == 0) ? "/" : "%";
            semantic_error("Line %d, col %d: Operator %s cannot be applied to types %s, %s\n", get_err_line(current), get_err_col(current), op, t1, t2);
            current->anotated_type = strdup("undef");
        }
    }
    else if (strcmp(current->type, "Plus") == 0 || strcmp(current->type, "Minus") == 0) {
        node *child = current->child; char *t1 = (child && child->anotated_type) ? child->anotated_type : "undef";
        if (strcmp(t1, "int") == 0 || strcmp(t1, "double") == 0) current->anotated_type = strdup(t1);
        else { char *op = (strcmp(current->type, "Plus") == 0) ? "+" : "-"; semantic_error("Line %d, col %d: Operator %s cannot be applied to type %s\n", get_err_line(current), get_err_col(current), op, t1); current->anotated_type = strdup("undef"); }
    }
    else if (strcmp(current->type, "Not") == 0) {
        node *child = current->child; char *t1 = (child && child->anotated_type) ? child->anotated_type : "undef";
        if (strcmp(t1, "boolean") != 0) semantic_error("Line %d, col %d: Operator ! cannot be applied to type %s\n", get_err_line(current), get_err_col(current), t1);
        current->anotated_type = strdup("boolean");
    }
    else if (strcmp(current->type, "And") == 0 || strcmp(current->type, "Or") == 0) {
        node *left = current->child; node *right = left ? left->next : NULL;
        char *t1 = (left && left->anotated_type) ? left->anotated_type : "undef";
        char *t2 = (right && right->anotated_type) ? right->anotated_type : "undef";
        if (strcmp(t1, "boolean") != 0 || strcmp(t2, "boolean") != 0) { char *op = (strcmp(current->type, "And") == 0) ? "&&" : "||"; semantic_error("Line %d, col %d: Operator %s cannot be applied to types %s, %s\n", get_err_line(current), get_err_col(current), op, t1, t2); }
        current->anotated_type = strdup("boolean");
    }
    else if (strcmp(current->type, "Lt") == 0 || strcmp(current->type, "Gt") == 0 || strcmp(current->type, "Le") == 0 || strcmp(current->type, "Ge") == 0) {
        node *left = current->child; node *right = left ? left->next : NULL;
        char *t1 = (left && left->anotated_type) ? left->anotated_type : "undef";
        char *t2 = (right && right->anotated_type) ? right->anotated_type : "undef";
        int is_num1 = (strcmp(t1, "int") == 0 || strcmp(t1, "double") == 0);
        int is_num2 = (strcmp(t2, "int") == 0 || strcmp(t2, "double") == 0);
        if (!(is_num1 && is_num2)) { char *op = (strcmp(current->type, "Lt") == 0) ? "<" : (strcmp(current->type, "Gt") == 0) ? ">" : (strcmp(current->type, "Le") == 0) ? "<=" : ">="; semantic_error("Line %d, col %d: Operator %s cannot be applied to types %s, %s\n", get_err_line(current), get_err_col(current), op, t1, t2); }
        current->anotated_type = strdup("boolean");
    }
    else if (strcmp(current->type, "Eq") == 0 || strcmp(current->type, "Ne") == 0) {
        node *left = current->child; node *right = left ? left->next : NULL;
        char *t1 = (left && left->anotated_type) ? left->anotated_type : "undef";
        char *t2 = (right && right->anotated_type) ? right->anotated_type : "undef";
        int valid = 0;
        if (strcmp(t1, t2) == 0 && strcmp(t1, "String[]") != 0 && strcmp(t1, "void") != 0 && strcmp(t1, "undef") != 0) valid = 1; 
        else if ((strcmp(t1, "int") == 0 || strcmp(t1, "double") == 0) && (strcmp(t2, "int") == 0 || strcmp(t2, "double") == 0)) valid = 1;
        if (!valid) { char *op = (strcmp(current->type, "Eq") == 0) ? "==" : "!="; semantic_error("Line %d, col %d: Operator %s cannot be applied to types %s, %s\n", get_err_line(current), get_err_col(current), op, t1, t2); }
        current->anotated_type = strdup("boolean");
    }
    else if (strcmp(current->type, "Xor") == 0) {
        node *left = current->child; node *right = left ? left->next : NULL;
        char *t1 = (left && left->anotated_type) ? left->anotated_type : "undef";
        char *t2 = (right && right->anotated_type) ? right->anotated_type : "undef";
        if ((strcmp(t1, "int") == 0 && strcmp(t2, "int") == 0) ||
            (strcmp(t1, "boolean") == 0 && strcmp(t2, "boolean") == 0)) {
            current->anotated_type = strdup(t1);
        } else {
            semantic_error("Line %d, col %d: Operator ^ cannot be applied to types %s, %s\n", get_err_line(current), get_err_col(current), t1, t2);
            current->anotated_type = strdup("undef");
        }
    }
    else if (strcmp(current->type, "Lshift") == 0 || strcmp(current->type, "Rshift") == 0) {
        node *left = current->child; node *right = left ? left->next : NULL;
        char *t1 = (left && left->anotated_type) ? left->anotated_type : "undef";
        char *t2 = (right && right->anotated_type) ? right->anotated_type : "undef";
        if (strcmp(t1, "int") == 0 && strcmp(t2, "int") == 0) {
            current->anotated_type = strdup("int");
        } else {
            char *op = (strcmp(current->type, "Lshift") == 0) ? "<<" : ">>";
            semantic_error("Line %d, col %d: Operator %s cannot be applied to types %s, %s\n", get_err_line(current), get_err_col(current), op, t1, t2);
            /* Sem operandos inteiros válidos, não há um tipo promovido válido. */
            current->anotated_type = strdup("undef");
        }
    }
    else if (strcmp(current->type, "Assign") == 0) {
        node *left = current->child; node *right = left ? left->next : NULL;
        char *t1 = (left && left->anotated_type) ? left->anotated_type : "undef";
        char *t2 = (right && right->anotated_type) ? right->anotated_type : "undef";
        int valid = 0;
        if (strcmp(t1, t2) == 0 && strcmp(t1, "String[]") != 0 && strcmp(t1, "void") != 0 && strcmp(t1, "undef") != 0) valid = 1;
        else if (strcmp(t1, "double") == 0 && strcmp(t2, "int") == 0) valid = 1;
        if (!valid) semantic_error("Line %d, col %d: Operator = cannot be applied to types %s, %s\n", get_err_line(current), get_err_col(current), t1, t2);
        current->anotated_type = strdup(t1); 
    }
    else if (strcmp(current->type, "Length") == 0) {
        node *child = current->child; char *t1 = (child && child->anotated_type) ? child->anotated_type : "undef";
        if (strcmp(t1, "String[]") != 0) semantic_error("Line %d, col %d: Operator .length cannot be applied to type %s\n", get_err_line(current), get_err_col(current), t1);
        current->anotated_type = strdup("int");
    }
    else if (strcmp(current->type, "ParseArgs") == 0) {
        node *left = current->child; node *right = left ? left->next : NULL;
        char *t1 = (left && left->anotated_type) ? left->anotated_type : "undef";
        char *t2 = (right && right->anotated_type) ? right->anotated_type : "undef";
        if (strcmp(t1, "String[]") != 0 || strcmp(t2, "int") != 0) semantic_error("Line %d, col %d: Operator Integer.parseInt cannot be applied to types %s, %s\n", get_err_line(current), get_err_col(current), t1, t2);
        current->anotated_type = strdup("int");
    }
    else if (strcmp(current->type, "Print") == 0) {
        node *child = current->child; char *t1 = (child && child->anotated_type) ? child->anotated_type : "undef";
        if (!(strcmp(t1, "int") == 0 || strcmp(t1, "double") == 0 || strcmp(t1, "boolean") == 0 || strcmp(t1, "String") == 0)) {
            int e_l = child ? get_err_line(child) : get_err_line(current); int e_c = child ? get_err_col(child) : get_err_col(current);
            semantic_error("Line %d, col %d: Incompatible type %s in System.out.print statement\n", e_l, e_c, t1);
        }
    }
    else if (strcmp(current->type, "If") == 0 || strcmp(current->type, "While") == 0) {
        node *cond = current->child; char *t = (cond && cond->anotated_type) ? cond->anotated_type : "undef";
        if (strcmp(t, "boolean") != 0) {
            char *stmt_str = (strcmp(current->type, "If") == 0) ? "if" : "while";
            int e_l = cond ? get_err_line(cond) : get_err_line(current); int e_c = cond ? get_err_col(cond) : get_err_col(current);
            semantic_error("Line %d, col %d: Incompatible type %s in %s statement\n", e_l, e_c, t, stmt_str);
        }
    }
    else if (strcmp(current->type, "Return") == 0) {
        symbol *ret_sym = search_symbol(local_t, "return"); char *expected = ret_sym ? ret_sym->type : "void";
        node *ret_val = current->child; char *actual = ret_val ? (ret_val->anotated_type ? ret_val->anotated_type : "undef") : "void";
        int valid = 0;
        if (strcmp(expected, "void") == 0) { if (ret_val == NULL) valid = 1; }
        else if (strcmp(expected, actual) == 0 && strcmp(actual, "undef") != 0) valid = 1;
        else if (strcmp(expected, "double") == 0 && strcmp(actual, "int") == 0) valid = 1;
        if (!valid) { int e_l = ret_val ? get_err_line(ret_val) : get_err_line(current); int e_c = ret_val ? get_err_col(ret_val) : get_err_col(current); semantic_error("Line %d, col %d: Incompatible type %s in return statement\n", e_l, e_c, actual); }
    }
}
