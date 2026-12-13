CC     ?= gcc
FLEX   ?= flex
BISON  ?= win_bison
CFLAGS ?= -Wall -Wextra -std=c11 -g

TARGET = taintc.exe
SRCS   = parser.tab.c lex.yy.c ast.c symtab.c sema.c ir.c irgen.c cfg.c taint.c interp.c riscv.c main.c

all: $(TARGET)

parser.tab.c parser.tab.h: parser.y
	$(BISON) -d parser.y

lex.yy.c: lexer.l parser.tab.h
	$(FLEX) lexer.l

$(TARGET): $(SRCS)
	$(CC) $(CFLAGS) $(SRCS) -o $(TARGET)

clean:
	rm -f $(TARGET) parser.tab.c parser.tab.h lex.yy.c

.PHONY: all clean
