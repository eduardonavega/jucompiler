#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <inttypes.h>
#include "semantics.h"
#include "codegen.h"

/* Operandos LLVM: constantes normalizadas ou nomes de registos temporários.
   Não guardam identificadores/lexemas arbitrários neste pequeno array. */
typedef struct value {
    const char *type;
    char operand[64];
} value;

/* Listas ligadas, como as tabelas de símbolos das metas anteriores. */
typedef struct binding {
    const char *name;
    const char *type;
    const char *params;
    int id;
    int active;
    struct binding *next;
} binding;

typedef struct string_constant {
    node *literal;
    unsigned char *bytes;
    size_t length;
    int id;
    struct string_constant *next;
} string_constant;

static binding *globals, *locals;
static string_constant *strings;
static int temporary, label_number, current_block, terminated;
static const char *return_type;

static void *allocate(size_t size) {
    void *p = malloc(size);
    if (!p) { fprintf(stderr, "Out of memory\n"); exit(EXIT_FAILURE); }
    return p;
}

static int is(node *n, const char *category) {
    return n && strcmp(n->type, category) == 0;
}

static const char *llvm_type(const char *type) {
    if (strcmp(type, "int") == 0) return "i32";
    if (strcmp(type, "double") == 0) return "double";
    if (strcmp(type, "boolean") == 0) return "i1";
    if (strcmp(type, "String[]") == 0) return "%juc.args";
    if (strcmp(type, "String") == 0) return "i8*";
    return "void";
}

static const char *zero(const char *type) {
    if (strcmp(type, "double") == 0) return "0.000000e+00";
    if (strcmp(type, "String[]") == 0) return "zeroinitializer";
    return "0";
}

static value constant(const char *type, const char *operand) {
    value result;
    result.type = type;
    snprintf(result.operand, sizeof(result.operand), "%s", operand);
    return result;
}

static value new_value(const char *type) {
    value result;
    result.type = type;
    snprintf(result.operand, sizeof(result.operand), "%%r%d", temporary++);
    return result;
}

static void label(int number) {
    printf("b%d:\n", number);
    current_block = number;
    terminated = 0;
}

static void jump(int target) {
    printf("  br label %%b%d\n", target);
    terminated = 1;
}

static void branch(value condition, int yes, int no) {
    printf("  br i1 %s, label %%b%d, label %%b%d\n", condition.operand, yes, no);
    terminated = 1;
}

static value promote(value input, const char *expected) {
    if (strcmp(input.type, "int") == 0 && strcmp(expected, "double") == 0) {
        value result = new_value("double");
        printf("  %s = sitofp i32 %s to double\n", result.operand, input.operand);
        return result;
    }
    return input;
}

static binding *add_binding(binding **list, const char *name, const char *type,
                            const char *params, int id) {
    binding *b = allocate(sizeof(*b));
    b->name = name; b->type = type; b->params = params; b->id = id; b->active = 1;
    b->next = *list; *list = b;
    return b;
}

static void free_bindings(binding **list) {
    while (*list) {
        binding *next = (*list)->next;
        free(*list); *list = next;
    }
}

static binding *variable(const char *name, int *global) {
    for (binding *b = locals; b; b = b->next)
        if (b->active && strcmp(b->name, name) == 0) { *global = 0; return b; }
    for (binding *b = globals; b; b = b->next)
        if (!b->params && strcmp(b->name, name) == 0) { *global = 1; return b; }
    fprintf(stderr, "Internal codegen error: unknown variable %s\n", name);
    exit(EXIT_FAILURE);
}

static binding *method(const char *name, const char *params) {
    for (binding *b = globals; b; b = b->next)
        if (b->params && strcmp(b->name, name) == 0 && strcmp(b->params, params) == 0)
            return b;
    fprintf(stderr, "Internal codegen error: unknown method %s%s\n", name, params);
    exit(EXIT_FAILURE);
}

static value load_variable(const char *name) {
    int global;
    binding *b = variable(name, &global);
    value result = new_value(b->type);
    printf("  %s = load %s, %s* %c%s%d\n", result.operand,
           llvm_type(b->type), llvm_type(b->type), global ? '@' : '%',
           global ? "g" : "v", b->id);
    return result;
}

static void store_variable(binding *b, int global, value input) {
    printf("  store %s %s, %s* %c%s%d\n", llvm_type(b->type), input.operand,
           llvm_type(b->type), global ? '@' : '%', global ? "g" : "v", b->id);
}

/* Decodificar os seis escapes aceites pelo lexer, preservando os bytes UTF-8. */
static void collect_strings(node *n) {
    for (; n; n = n->next) {
        if (is(n, "StrLit")) {
            string_constant *s = allocate(sizeof(*s));
            size_t size = strlen(n->value);
            s->literal = n; s->bytes = allocate(size); s->length = 0;
            s->id = strings ? strings->id + 1 : 0;
            for (size_t i = 1; i + 1 < size; i++) {
                unsigned char c = (unsigned char)n->value[i];
                if (c == '\\') {
                    c = (unsigned char)n->value[++i];
                    if (c == 'n') c = '\n';
                    else if (c == 'r') c = '\r';
                    else if (c == 't') c = '\t';
                    else if (c == 'f') c = '\f';
                }
                s->bytes[s->length++] = c;
            }
            s->next = strings; strings = s;
        }
        collect_strings(n->child);
    }
}

static value string_value(node *n) {
    for (string_constant *s = strings; s; s = s->next) {
        if (s->literal == n) {
            value result = new_value("String");
            printf("  %s = getelementptr [%zu x i8], [%zu x i8]* @.str%d, i32 0, i32 0\n",
                   result.operand, s->length + 1, s->length + 1, s->id);
            return result;
        }
    }
    fprintf(stderr, "Internal codegen error: missing string\n");
    exit(EXIT_FAILURE);
}

static char *clean_number(const char *text) {
    char *clean = allocate(strlen(text) + 1);
    size_t j = 0;
    for (const char *p = text; *p; p++) if (*p != '_') clean[j++] = *p;
    clean[j] = '\0';
    return clean;
}

static value expression(node *n);
static void statement(node *n);

/* RHS só é executado no bloco necessário; phi junta os dois caminhos. */
static value short_circuit(node *n) {
    int conjunction = is(n, "And");
    value left = expression(n->child);
    int left_block = current_block;
    int rhs = ++label_number, end = ++label_number;
    branch(left, conjunction ? rhs : end, conjunction ? end : rhs);
    label(rhs);
    value right = expression(n->child->next);
    int right_block = current_block;
    jump(end);
    label(end);
    value result = new_value("boolean");
    printf("  %s = phi i1 [ %s, %%b%d ], [ %s, %%b%d ]\n", result.operand,
           conjunction ? "false" : "true", left_block, right.operand, right_block);
    return result;
}

static value call(node *n) {
    node *id = n->child;
    binding *b = method(id->value, id->anotated_type);
    size_t count = 0;
    for (node *a = id->next; a; a = a->next) count++;
    value *arguments = allocate((count ? count : 1) * sizeof(*arguments));
    /* Avaliar em ordem antes de emitir call; cada valor preserva o seu resultado. */
    const char *formal = b->params + 1;
    size_t i = 0;
    for (node *a = id->next; a; a = a->next, i++) {
        arguments[i] = expression(a);
        if (strncmp(formal, "double", 6) == 0)
            arguments[i] = promote(arguments[i], "double");
        formal += strcspn(formal, ",)");
        if (*formal == ',') formal++;
    }
    value result = strcmp(b->type, "void") == 0 ? constant("void", "") : new_value(b->type);
    if (strcmp(b->type, "void") == 0) printf("  call void @m%d(", b->id);
    else printf("  %s = call %s @m%d(", result.operand, llvm_type(b->type), b->id);
    for (i = 0; i < count; i++) {
        if (i) printf(", ");
        printf("%s %s", llvm_type(arguments[i].type), arguments[i].operand);
    }
    printf(")\n");
    free(arguments);
    return result;
}

static value expression(node *n) {
    if (is(n, "Natural") || is(n, "Decimal")) {
        char *clean = clean_number(n->value);
        value result;
        if (is(n, "Natural")) {
            char operand[32];
            snprintf(operand, sizeof(operand), "%ld", strtol(clean, NULL, 10));
            result = constant("int", operand);
        } else {
            double number = strtod(clean, NULL);
            uint64_t bits;
            memcpy(&bits, &number, sizeof(bits));
            char operand[32];
            snprintf(operand, sizeof(operand), "0x%016" PRIX64, bits);
            result = constant("double", operand);
        }
        free(clean);
        return result;
    }
    if (is(n, "BoolLit")) return constant("boolean", n->value);
    if (is(n, "StrLit")) return string_value(n);
    if (is(n, "Identifier")) return load_variable(n->value);
    if (is(n, "Call")) return call(n);
    if (is(n, "And") || is(n, "Or")) return short_circuit(n);
    if (is(n, "Assign")) {
        int global;
        binding *b = variable(n->child->value, &global);
        value result = promote(expression(n->child->next), b->type);
        store_variable(b, global, result);
        return result;
    }
    if (is(n, "Length")) {
        value array = expression(n->child), result = new_value("int");
        printf("  %s = extractvalue %%juc.args %s, 0\n", result.operand, array.operand);
        return result;
    }
    if (is(n, "ParseArgs")) {
        value array = expression(n->child);
        value index = expression(n->child->next);
        value data = new_value("String"), address = new_value("String"), text = new_value("String");
        value result = new_value("int");
        printf("  %s = extractvalue %%juc.args %s, 1\n", data.operand, array.operand);
        printf("  %s = getelementptr i8*, i8** %s, i32 %s\n", address.operand, data.operand, index.operand);
        printf("  %s = load i8*, i8** %s\n", text.operand, address.operand);
        printf("  %s = call i32 @atoi(i8* %s)\n", result.operand, text.operand);
        return result;
    }
    value left = expression(n->child);
    if (is(n, "Plus")) return left;
    if (is(n, "Minus")) {
        value result = new_value(left.type);
        if (strcmp(left.type, "double") == 0)
            printf("  %s = fneg double %s\n", result.operand, left.operand);
        else printf("  %s = sub i32 0, %s\n", result.operand, left.operand);
        return result;
    }
    if (is(n, "Not")) {
        value result = new_value("boolean");
        printf("  %s = xor i1 %s, true\n", result.operand, left.operand);
        return result;
    }
    value right = expression(n->child->next);
    value result = new_value(n->anotated_type);
    if (is(n, "Lshift") || is(n, "Rshift")) {
        value distance = new_value("int");
        printf("  %s = and i32 %s, 31\n", distance.operand, right.operand);
        printf("  %s = %s i32 %s, %s\n", result.operand,
               is(n, "Lshift") ? "shl" : "ashr", left.operand, distance.operand);
        return result;
    }
    if (is(n, "Xor")) {
        printf("  %s = xor %s %s, %s\n", result.operand, llvm_type(left.type), left.operand, right.operand);
        return result;
    }
    int floating = strcmp(left.type, "double") == 0 || strcmp(right.type, "double") == 0;
    if (floating) { left = promote(left, "double"); right = promote(right, "double"); }
    const char *op = NULL;
    if (is(n, "Add")) op = floating ? "fadd" : "add";
    else if (is(n, "Sub")) op = floating ? "fsub" : "sub";
    else if (is(n, "Mul")) op = floating ? "fmul" : "mul";
    else if (is(n, "Div") || is(n, "Mod")) {
        if (!floating) {
            printf("  %s = call i32 @juc.%s(i32 %s, i32 %s)\n", result.operand,
                   is(n, "Div") ? "div" : "rem", left.operand, right.operand);
            return result;
        }
        op = is(n, "Div") ? "fdiv" : "frem";
    }
    if (op) {
        printf("  %s = %s %s %s, %s\n", result.operand, op, llvm_type(left.type), left.operand, right.operand);
        return result;
    }
    const char *predicate = NULL;
    if (is(n, "Eq")) predicate = floating ? "oeq" : "eq";
    else if (is(n, "Ne")) predicate = floating ? "une" : "ne";
    else if (is(n, "Lt")) predicate = floating ? "olt" : "slt";
    else if (is(n, "Le")) predicate = floating ? "ole" : "sle";
    else if (is(n, "Gt")) predicate = floating ? "ogt" : "sgt";
    else if (is(n, "Ge")) predicate = floating ? "oge" : "sge";
    if (!predicate) { fprintf(stderr, "Internal codegen error: %s\n", n->type); exit(EXIT_FAILURE); }
    printf("  %s = %s %s %s %s, %s\n", result.operand, floating ? "fcmp" : "icmp",
           predicate, llvm_type(left.type), left.operand, right.operand);
    return result;
}

static void statement_list(node *first) {
    for (node *n = first; n && !terminated; n = n->next) statement(n);
}

static void print_value(value v) {
    const char *format = "str";
    int length = 3;
    if (strcmp(v.type, "boolean") == 0) {
        value text = new_value("String");
        printf("  %s = select i1 %s, i8* getelementptr ([5 x i8], [5 x i8]* @.true, i32 0, i32 0), i8* getelementptr ([6 x i8], [6 x i8]* @.false, i32 0, i32 0)\n", text.operand, v.operand);
        v = text;
    } else if (strcmp(v.type, "int") == 0) format = "int";
    else if (strcmp(v.type, "double") == 0) { format = "real"; length = 6; }
    printf("  call i32 (i8*, ...) @printf(i8* getelementptr ([%d x i8], [%d x i8]* @.fmt.%s, i32 0, i32 0), %s %s)\n",
           length, length, format, llvm_type(v.type), v.operand);
}

static void statement(node *n) {
    if (!n || terminated) return;
    if (is(n, "Block") || is(n, "MethodBody")) statement_list(n->child);
    else if (is(n, "VarDecl")) {
        /* O slot existe desde a entrada, mas o âmbito só começa na declaração. */
        for (binding *b = locals; b; b = b->next)
            if (strcmp(b->name, n->child->next->value) == 0) b->active = 1;
    }
    else if (is(n, "If")) {
        node *condition = n->child, *yes = condition->next, *no = yes->next;
        value test = expression(condition);
        int then_block = ++label_number, else_block = ++label_number, end = ++label_number;
        branch(test, then_block, else_block);
        label(then_block); statement(yes);
        int then_returns = terminated;
        if (!terminated) jump(end);
        label(else_block); statement(no);
        int else_returns = terminated;
        if (!terminated) jump(end);
        if (then_returns && else_returns) terminated = 1;
        else label(end);
    } else if (is(n, "While")) {
        int condition = ++label_number, body = ++label_number, end = ++label_number;
        jump(condition);
        label(condition);
        value test = expression(n->child);
        branch(test, body, end);
        label(body); statement(n->child->next);
        if (!terminated) jump(condition);
        label(end);
    } else if (is(n, "Return")) {
        if (!n->child) printf("  ret void\n");
        else {
            value result = promote(expression(n->child), return_type);
            printf("  ret %s %s\n", llvm_type(return_type), result.operand);
        }
        terminated = 1;
    } else if (is(n, "Print")) print_value(expression(n->child));
    else (void)expression(n);
}

static void function(node *decl) {
    node *header = decl->child;
    node *id = header->child->next, *params = id->next;
    symbol *return_symbol = decl->method_table->first;
    return_type = return_symbol->type;
    /* A assinatura guardada na tabela local identifica o mesmo método global. */
    size_t size = 3;
    for (node *p = params->child; p; p = p->next) {
        const char *type = is(p->child, "Int") ? "int" : is(p->child, "Double") ? "double" : is(p->child, "Bool") ? "boolean" : "String[]";
        size += strlen(type) + (p->next != NULL);
    }
    char *signature = allocate(size);
    strcpy(signature, "(");
    for (node *p = params->child; p; p = p->next) {
        const char *type = is(p->child, "Int") ? "int" : is(p->child, "Double") ? "double" : is(p->child, "Bool") ? "boolean" : "String[]";
        strcat(signature, type); if (p->next) strcat(signature, ",");
    }
    strcat(signature, ")");
    binding *b = method(id->value, signature);
    free(signature);
    temporary = label_number = current_block = terminated = 0;
    printf("define %s @m%d(", llvm_type(return_type), b->id);
    int i = 0;
    for (symbol *s = return_symbol->next; s; s = s->next) {
        if (s->is_param) {
            if (i) printf(", ");
            printf("%s %%p%d", llvm_type(s->type), i++);
        }
    }
    printf(") {\n"); label(0);
    int id_number = 0, parameter = 0;
    for (symbol *s = return_symbol->next; s; s = s->next) {
        binding *local = add_binding(&locals, s->name, s->type, NULL, id_number++);
        local->active = s->is_param;
        printf("  %%v%d = alloca %s\n", local->id, llvm_type(s->type));
        if (s->is_param) {
            char operand[32]; snprintf(operand, sizeof(operand), "%%p%d", parameter++);
            store_variable(local, 0, constant(s->type, operand));
        } else store_variable(local, 0, constant(s->type, zero(s->type)));
    }
    statement(decl->child->next);
    if (!terminated) {
        if (strcmp(return_type, "void") == 0) printf("  ret void\n");
        else printf("  ret %s %s\n", llvm_type(return_type), zero(return_type));
    }
    printf("}\n\n");
    free_bindings(&locals);
}

static void runtime(void) {
    printf("%%juc.args = type { i32, i8** }\n"
           "declare i32 @printf(i8*, ...)\n"
           "declare i32 @atoi(i8*)\n\n"
           "@.fmt.int = private unnamed_addr constant [3 x i8] c\"%%d\\00\"\n"
           "@.fmt.real = private unnamed_addr constant [6 x i8] c\"%%.16e\\00\"\n"
           "@.fmt.str = private unnamed_addr constant [3 x i8] c\"%%s\\00\"\n"
           "@.true = private unnamed_addr constant [5 x i8] c\"true\\00\"\n"
           "@.false = private unnamed_addr constant [6 x i8] c\"false\\00\"\n\n");
    /* Java conserva MIN_VALUE / -1 e define MIN_VALUE % -1 como zero.
       sdiv/srem diretos podem gerar poison para este caso no LLVM. */
    printf("define internal i32 @juc.div(i32 %%a, i32 %%b) {\n"
           "entry:\n  %%min = icmp eq i32 %%a, -2147483648\n"
           "  %%neg = icmp eq i32 %%b, -1\n  %%overflow = and i1 %%min, %%neg\n"
           "  br i1 %%overflow, label %%special, label %%normal\n"
           "special:\n  ret i32 -2147483648\n"
           "normal:\n  %%q = sdiv i32 %%a, %%b\n  ret i32 %%q\n}\n\n"
           "define internal i32 @juc.rem(i32 %%a, i32 %%b) {\n"
           "entry:\n  %%neg = icmp eq i32 %%b, -1\n"
           "  br i1 %%neg, label %%special, label %%normal\n"
           "special:\n  ret i32 0\n"
           "normal:\n  %%q = srem i32 %%a, %%b\n  ret i32 %%q\n}\n\n"
           "define internal i32 @juc.argument(i32 %%argc, i8** %%argv, i32 %%index) {\n"
           "entry:\n  %%present = icmp slt i32 %%index, %%argc\n"
           "  br i1 %%present, label %%read, label %%absent\n"
           "read:\n  %%address = getelementptr i8*, i8** %%argv, i32 %%index\n"
           "  %%text = load i8*, i8** %%address\n"
           "  %%number = call i32 @atoi(i8* %%text)\n  ret i32 %%number\n"
           "absent:\n  ret i32 0\n}\n\n");
}

static void entry_point(void) {
    binding *entry = NULL, *empty = NULL, *first = NULL;
    /* String[] é a entrada usual; na sua ausência, aceitar main() ou parâmetros
       primitivos inteiros da linha de comandos, como descrito no enunciado. */
    for (symbol *s = global_table->first; s; s = s->next) {
        if (s->params && strcmp(s->name, "main") == 0) {
            binding *b = method(s->name, s->params);
            if (!first) first = b;
            if (strcmp(s->params, "()") == 0) empty = b;
            if (strcmp(s->params, "(String[])") == 0) entry = b;
        }
    }
    if (!entry) entry = empty ? empty : first;
    temporary = 0;
    printf("define i32 @main(i32 %%argc, i8** %%argv) {\nb0:\n");
    if (entry) {
        value *arguments;
        size_t count = 0;
        const char *formal = entry->params + 1;
        for (const char *p = formal; *p != ')'; p++) if (*p == ',') count++;
        if (*formal != ')') count++;
        arguments = allocate((count ? count : 1) * sizeof(*arguments));
        for (size_t i = 0; i < count; i++) {
            if (strncmp(formal, "String[]", 8) == 0) {
                value length = new_value("int"), data = new_value("String"), part = new_value("String[]");
                arguments[i] = new_value("String[]");
                printf("  %s = sub i32 %%argc, 1\n", length.operand);
                printf("  %s = getelementptr i8*, i8** %%argv, i32 1\n", data.operand);
                printf("  %s = insertvalue %%juc.args undef, i32 %s, 0\n", part.operand, length.operand);
                printf("  %s = insertvalue %%juc.args %s, i8** %s, 1\n", arguments[i].operand, part.operand, data.operand);
            } else {
                value number = new_value("int");
                printf("  %s = call i32 @juc.argument(i32 %%argc, i8** %%argv, i32 %zu)\n", number.operand, i + 1);
                if (strncmp(formal, "double", 6) == 0) arguments[i] = promote(number, "double");
                else if (strncmp(formal, "boolean", 7) == 0) {
                    arguments[i] = new_value("boolean");
                    printf("  %s = icmp ne i32 %s, 0\n", arguments[i].operand, number.operand);
                } else arguments[i] = number;
            }
            formal += strcspn(formal, ",)"); if (*formal == ',') formal++;
        }
        printf("  call %s @m%d(", llvm_type(entry->type), entry->id);
        for (size_t i = 0; i < count; i++) {
            if (i) printf(", ");
            printf("%s %s", llvm_type(arguments[i].type), arguments[i].operand);
        }
        printf(")\n"); free(arguments);
    }
    printf("  ret i32 0\n}\n");
}

void codegen_program(node *root) {
    globals = locals = NULL; strings = NULL;
    collect_strings(root);
    runtime();
    for (string_constant *s = strings; s; s = s->next) {
        printf("@.str%d = private unnamed_addr constant [%zu x i8] c\"", s->id, s->length + 1);
        for (size_t i = 0; i < s->length; i++) printf("\\%02X", (unsigned)s->bytes[i]);
        printf("\\00\"\n");
    }
    int id = 0;
    for (symbol *s = global_table->first; s; s = s->next) {
        binding *b = add_binding(&globals, s->name, s->type, s->params, id++);
        if (!s->params) printf("@g%d = global %s %s\n", b->id, llvm_type(b->type), zero(b->type));
    }
    printf("\n");
    for (node *decl = root->child->next; decl; decl = decl->next)
        if (is(decl, "MethodDecl")) function(decl);
    entry_point();
    free_bindings(&globals);
    while (strings) {
        string_constant *next = strings->next;
        free(strings->bytes); free(strings); strings = next;
    }
}
