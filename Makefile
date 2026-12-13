CC      = gcc
FLEX   ?= flex
BISON  ?= win_bison
CFLAGS ?= -Wall -Wextra -std=c11 -g -Iinclude -Ibuild

BUILD_DIR = build
TARGET    = taintc.exe

GEN_PARSER_C = $(BUILD_DIR)/parser.tab.c
GEN_PARSER_H = $(BUILD_DIR)/parser.tab.h
GEN_LEXER_C  = $(BUILD_DIR)/lex.yy.c

FRONTEND_SRCS = src/frontend/ast.c src/frontend/symtab.c src/frontend/sema.c
MIDDLE_SRCS   = src/middle/ir.c src/middle/irgen.c src/middle/cfg.c src/middle/taint.c
BACKEND_SRCS  = src/backend/interp.c src/backend/riscv.c
DRIVER_SRCS   = src/main.c

ALL_SRCS = $(GEN_PARSER_C) $(GEN_LEXER_C) $(FRONTEND_SRCS) $(MIDDLE_SRCS) $(BACKEND_SRCS) $(DRIVER_SRCS)

all: $(TARGET)

$(BUILD_DIR):
	@if not exist $(BUILD_DIR) mkdir $(BUILD_DIR)

$(GEN_PARSER_C) $(GEN_PARSER_H): src/frontend/parser.y | $(BUILD_DIR)
	$(BISON) -d -o $(GEN_PARSER_C) src/frontend/parser.y

$(GEN_LEXER_C): src/frontend/lexer.l $(GEN_PARSER_H) | $(BUILD_DIR)
	$(FLEX) -o $(GEN_LEXER_C) src/frontend/lexer.l

$(TARGET): $(ALL_SRCS)
	$(CC) $(CFLAGS) $(ALL_SRCS) -o $(TARGET)

test: $(TARGET)
	powershell -ExecutionPolicy Bypass -File tests/run_tests.ps1

web: $(TARGET)
	python web/server.py

clean:
	@if exist $(BUILD_DIR) rmdir /s /q $(BUILD_DIR)
	@if exist $(TARGET) del /q $(TARGET)

.PHONY: all test web clean
