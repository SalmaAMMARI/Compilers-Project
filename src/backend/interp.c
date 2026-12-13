#include "interp.h"

#include <stdlib.h>

static long read_op(Operand op, const long *symbols, const long *temps)
{
    switch (op.kind) {
        case OPERAND_CONST:  return op.value;
        case OPERAND_SYMBOL: return symbols[op.id];
        case OPERAND_TEMP:   return temps[op.id];
        default:             return 0;
    }
}

static void write_op(Operand op, long val, long *symbols, long *temps)
{
    if (op.kind == OPERAND_SYMBOL) {
        symbols[op.id] = val;
    } else if (op.kind == OPERAND_TEMP) {
        temps[op.id] = val;
    }
}

int ir_interpret(const IRProgram *ir, const SemanticContext *sem, FILE *in, FILE *out)
{
    int n = ir->instr_count;
    if (n == 0) {
        return 0;
    }

    IRInstr **arr = (IRInstr **)malloc((size_t)n * sizeof(IRInstr *));
    unsigned max_sym = sem->next_symbol_id + 1;
    unsigned max_tmp = ir->next_temp + 1;
    unsigned max_lbl = ir->next_label + 1;

    long *symbols = (long *)calloc(max_sym, sizeof(long));
    long *temps = (long *)calloc(max_tmp, sizeof(long));
    int *labels = (int *)malloc((size_t)max_lbl * sizeof(int));

    if (arr == NULL || symbols == NULL || temps == NULL || labels == NULL) {
        fprintf(stderr, "fatal: out of memory in interpreter\n");
        free(arr); free(symbols); free(temps); free(labels);
        return 1;
    }

    for (unsigned i = 0; i < max_lbl; ++i) {
        labels[i] = -1;
    }

    int k = 0;
    for (IRInstr *ins = ir->head; ins != NULL; ins = ins->next) {
        if (ins->op == IR_LABEL && ins->label < max_lbl) {
            labels[ins->label] = k;
        }
        arr[k++] = ins;
    }

    int pc = 0;
    int status = 0;
    while (pc < n) {
        const IRInstr *ins = arr[pc];
        switch (ins->op) {
            case IR_LABEL:
            case IR_PC_PUSH:
            case IR_PC_POP:
                pc++;
                break;
            case IR_JUMP:
                pc = labels[ins->label];
                break;
            case IR_BRANCH_FALSE: {
                long c = read_op(ins->left, symbols, temps);
                pc = (c == 0) ? labels[ins->label] : pc + 1;
                break;
            }
            case IR_COPY:
            case IR_CALL_SANITIZE:
                write_op(ins->result, read_op(ins->left, symbols, temps), symbols, temps);
                pc++;
                break;
            case IR_NEG:
                write_op(ins->result, -read_op(ins->left, symbols, temps), symbols, temps);
                pc++;
                break;
            case IR_NOT:
                write_op(ins->result, !read_op(ins->left, symbols, temps), symbols, temps);
                pc++;
                break;
            case IR_ADD:
                write_op(ins->result, read_op(ins->left, symbols, temps) + read_op(ins->right, symbols, temps), symbols, temps);
                pc++;
                break;
            case IR_SUB:
                write_op(ins->result, read_op(ins->left, symbols, temps) - read_op(ins->right, symbols, temps), symbols, temps);
                pc++;
                break;
            case IR_MUL:
                write_op(ins->result, read_op(ins->left, symbols, temps) * read_op(ins->right, symbols, temps), symbols, temps);
                pc++;
                break;
            case IR_DIV: {
                long r = read_op(ins->right, symbols, temps);
                if (r == 0) {
                    fprintf(stderr, "runtime error @ %d:%d: division by zero\n",
                            ins->pos.line, ins->pos.column);
                    status = 1;
                    pc = n;
                    break;
                }
                write_op(ins->result, read_op(ins->left, symbols, temps) / r, symbols, temps);
                pc++;
                break;
            }
            case IR_EQ:
                write_op(ins->result, read_op(ins->left, symbols, temps) == read_op(ins->right, symbols, temps), symbols, temps);
                pc++;
                break;
            case IR_NE:
                write_op(ins->result, read_op(ins->left, symbols, temps) != read_op(ins->right, symbols, temps), symbols, temps);
                pc++;
                break;
            case IR_LT:
                write_op(ins->result, read_op(ins->left, symbols, temps) < read_op(ins->right, symbols, temps), symbols, temps);
                pc++;
                break;
            case IR_LE:
                write_op(ins->result, read_op(ins->left, symbols, temps) <= read_op(ins->right, symbols, temps), symbols, temps);
                pc++;
                break;
            case IR_GT:
                write_op(ins->result, read_op(ins->left, symbols, temps) > read_op(ins->right, symbols, temps), symbols, temps);
                pc++;
                break;
            case IR_GE:
                write_op(ins->result, read_op(ins->left, symbols, temps) >= read_op(ins->right, symbols, temps), symbols, temps);
                pc++;
                break;
            case IR_AND:
                write_op(ins->result, (read_op(ins->left, symbols, temps) != 0) && (read_op(ins->right, symbols, temps) != 0), symbols, temps);
                pc++;
                break;
            case IR_OR:
                write_op(ins->result, (read_op(ins->left, symbols, temps) != 0) || (read_op(ins->right, symbols, temps) != 0), symbols, temps);
                pc++;
                break;
            case IR_PRINT:
                fprintf(out, "%ld\n", read_op(ins->left, symbols, temps));
                pc++;
                break;
            case IR_CALL_INPUT: {
                long v = 0;
                if (fscanf(in, "%ld", &v) != 1) {
                    v = 0;
                }
                write_op(ins->result, v, symbols, temps);
                pc++;
                break;
            }
            case IR_CALL_SINK:
                fprintf(out, "[%s] %ld\n",
                        ins->callee ? ins->callee : "sink",
                        read_op(ins->left, symbols, temps));
                pc++;
                break;
        }
    }

    free(arr);
    free(symbols);
    free(temps);
    free(labels);
    return status;
}
