CC = gcc
CFLAGS = -O2 -Wall -Wextra
SOURCES = y.tab.c lex.yy.c ast.c semantics.c codegen.c

jucompiler: $(SOURCES) ast.h semantics.h codegen.h
	$(CC) $(CFLAGS) $(SOURCES) -o $@

y.tab.c: jucompiler.y
	yacc -d jucompiler.y

lex.yy.c: jucompiler.l y.tab.c
	lex jucompiler.l

test: jucompiler
	./run_tests.sh

clean:
	rm -f jucompiler y.tab.c y.tab.h lex.yy.c

.PHONY: test clean
