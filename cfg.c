#include "cfg.h"

#include <stdlib.h>
#include <string.h>

static void add_edge_int(int **arr, int *count, int val)
{
    for (int i = 0; i < *count; ++i) {
        if ((*arr)[i] == val) {
            return;
        }
    }
    int *next = (int *)realloc(*arr, (size_t)(*count + 1) * sizeof(int));
    if (next == NULL) {
        fprintf(stderr, "fatal: out of memory\n");
        exit(EXIT_FAILURE);
    }
    next[*count] = val;
    *arr = next;
    *count += 1;
}

static void cfg_add_edge(CFG *cfg, int from_idx, int to_idx)
{
    if (from_idx < 0 || from_idx >= cfg->block_count ||
        to_idx < 0 || to_idx >= cfg->block_count) {
        return;
    }
    add_edge_int(&cfg->blocks[from_idx].succs, &cfg->blocks[from_idx].succ_count, to_idx);
    add_edge_int(&cfg->blocks[to_idx].preds, &cfg->blocks[to_idx].pred_count, from_idx);
}

void cfg_build(CFG *cfg, const IRProgram *ir)
{
    memset(cfg, 0, sizeof(*cfg));
    int n = ir->instr_count;
    if (n == 0) {
        return;
    }

    cfg->instrs = (IRInstr **)malloc((size_t)n * sizeof(IRInstr *));
    if (cfg->instrs == NULL) {
        fprintf(stderr, "fatal: out of memory\n");
        exit(EXIT_FAILURE);
    }
    cfg->instr_count = n;

    int k = 0;
    for (IRInstr *i = ir->head; i != NULL; i = i->next) {
        i->index = k;
        cfg->instrs[k++] = i;
    }

    /* Map label -> instruction index */
    unsigned max_label = ir->next_label;
    int *label_to_instr = (int *)malloc((size_t)(max_label + 1) * sizeof(int));
    if (label_to_instr == NULL) {
        fprintf(stderr, "fatal: out of memory\n");
        exit(EXIT_FAILURE);
    }
    for (unsigned l = 0; l <= max_label; ++l) {
        label_to_instr[l] = -1;
    }
    for (int i = 0; i < n; ++i) {
        if (cfg->instrs[i]->op == IR_LABEL) {
            label_to_instr[cfg->instrs[i]->label] = i;
        }
    }

    /* Identify leaders (Chapter 6 section 8.2) */
    unsigned char *is_leader = (unsigned char *)calloc((size_t)n, 1);
    if (is_leader == NULL) {
        fprintf(stderr, "fatal: out of memory\n");
        exit(EXIT_FAILURE);
    }
    is_leader[0] = 1;
    for (int i = 0; i < n; ++i) {
        IRInstr *ins = cfg->instrs[i];
        if (ins->op == IR_LABEL) {
            is_leader[i] = 1;
        }
        if (ins->op == IR_JUMP || ins->op == IR_BRANCH_FALSE) {
            if (ins->label < max_label && label_to_instr[ins->label] >= 0) {
                is_leader[label_to_instr[ins->label]] = 1;
            }
            if (i + 1 < n) {
                is_leader[i + 1] = 1;
            }
        }
    }

    /* Count blocks */
    int bcount = 0;
    for (int i = 0; i < n; ++i) {
        if (is_leader[i]) {
            bcount++;
        }
    }

    cfg->blocks = (BasicBlock *)calloc((size_t)bcount, sizeof(BasicBlock));
    int *instr_to_block = (int *)malloc((size_t)n * sizeof(int));
    if (cfg->blocks == NULL || instr_to_block == NULL) {
        fprintf(stderr, "fatal: out of memory\n");
        exit(EXIT_FAILURE);
    }
    cfg->block_count = bcount;

    int cur_b = -1;
    for (int i = 0; i < n; ++i) {
        if (is_leader[i]) {
            cur_b++;
            cfg->blocks[cur_b].id = cur_b + 1;
            cfg->blocks[cur_b].first = i;
        }
        cfg->blocks[cur_b].last = i;
        instr_to_block[i] = cur_b;
    }

    /* Build edges */
    for (int b = 0; b < bcount; ++b) {
        int last_i = cfg->blocks[b].last;
        IRInstr *last = cfg->instrs[last_i];
        if (last->op == IR_JUMP) {
            int target_i = label_to_instr[last->label];
            if (target_i >= 0) {
                cfg_add_edge(cfg, b, instr_to_block[target_i]);
            }
        } else if (last->op == IR_BRANCH_FALSE) {
            if (last_i + 1 < n) {
                cfg_add_edge(cfg, b, instr_to_block[last_i + 1]);
            }
            int target_i = label_to_instr[last->label];
            if (target_i >= 0) {
                cfg_add_edge(cfg, b, instr_to_block[target_i]);
            }
        } else {
            if (last_i + 1 < n) {
                cfg_add_edge(cfg, b, instr_to_block[last_i + 1]);
            }
        }
    }

    free(instr_to_block);
    free(is_leader);
    free(label_to_instr);
}

void cfg_free(CFG *cfg)
{
    for (int b = 0; b < cfg->block_count; ++b) {
        free(cfg->blocks[b].succs);
        free(cfg->blocks[b].preds);
    }
    free(cfg->blocks);
    free(cfg->instrs);
    memset(cfg, 0, sizeof(*cfg));
}

void cfg_dump(const CFG *cfg, const SemanticContext *sem, FILE *out)
{
    char line[256];
    for (int b = 0; b < cfg->block_count; ++b) {
        const BasicBlock *bb = &cfg->blocks[b];
        fprintf(out, "B%d (preds:", bb->id);
        for (int p = 0; p < bb->pred_count; ++p) {
            fprintf(out, " B%d", cfg->blocks[bb->preds[p]].id);
        }
        fprintf(out, " | succs:");
        for (int s = 0; s < bb->succ_count; ++s) {
            fprintf(out, " B%d", cfg->blocks[bb->succs[s]].id);
        }
        fprintf(out, "):\n");
        for (int i = bb->first; i <= bb->last; ++i) {
            ir_format_instr(cfg->instrs[i], sem, line, sizeof(line));
            fprintf(out, "  [%d] %s\n", i, line);
        }
    }
}
