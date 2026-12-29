#ifndef CODEGEN_H
#define CODEGEN_H

#include "ast.h"

/* Recebe uma AST já verificada e anotada pela análise semântica. */
void codegen_program(node *root);

#endif
