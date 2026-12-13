#include "taint.h"

#include <stdlib.h>
#include <string.h>

#define MAX_PC_DEPTH 64

typedef struct PCState {
    int depth;
    unsigned masks[MAX_PC_DEPTH];
    int origins[MAX_PC_DEPTH];
} PCState;

static unsigned pc_combined_mask(const PCState *pc)
{
    unsigned m = TAINT_NONE;
    for (int i = 0; i < pc->depth; ++i) {
        m |= pc->masks[i];
    }
    return m;
}

static int pc_first_origin(const PCState *pc)
{
    for (int i = pc->depth - 1; i >= 0; --i) {
        if (pc->masks[i] != TAINT_NONE && pc->origins[i] >= 0) {
            return pc->origins[i];
        }
    }
    return -1;
}

static int operand_slot(Operand op, int num_symbols)
{
    if (op.kind == OPERAND_SYMBOL && op.id > 0) {
        return (int)(op.id - 1);
    }
    if (op.kind == OPERAND_TEMP && op.id > 0) {
        return num_symbols + (int)(op.id - 1);
    }
    return -1;
}

static void slot_name(int slot, int num_symbols, const SemanticContext *sem, char *buf, size_t buf_size)
{
    if (slot < num_symbols) {
        unsigned id = (unsigned)(slot + 1);
        const Symbol *s = symtab_find_by_id(sem, id);
        if (s != NULL && s->name != NULL) {
            snprintf(buf, buf_size, "%s#%u", s->name, id);
        } else {
            snprintf(buf, buf_size, "sym#%u", id);
        }
    } else {
        unsigned id = (unsigned)(slot - num_symbols + 1);
        snprintf(buf, buf_size, "t%u", id);
    }
}

void taint_format_mask(unsigned mask, char *buf, size_t buf_size)
{
    if (mask == TAINT_NONE) {
        snprintf(buf, buf_size, "CLEAN");
        return;
    }
    size_t pos = 0;
    buf[0] = '\0';
    struct { unsigned bit; const char *name; } kinds[] = {
        { TAINT_SQL,  "SQL"  },
        { TAINT_HTML, "HTML" },
        { TAINT_CMD,  "CMD"  }
    };
    for (int i = 0; i < 3; ++i) {
        if (mask & kinds[i].bit) {
            int n = snprintf(buf + pos, buf_size - pos, "%s%s",
                             pos > 0 ? "|" : "", kinds[i].name);
            if (n > 0 && (size_t)n < buf_size - pos) {
                pos += (size_t)n;
            }
        }
    }
}

static void build_leak_path(const CFG *cfg, const SemanticContext *sem,
                            int start_instr, int sink_instr,
                            const int *origin_instr, TaintViolation *v)
{
    int n = cfg->instr_count;
    int cap = n + 4;
    TaintStep *rev = (TaintStep *)calloc((size_t)cap, sizeof(TaintStep));
    unsigned char *visited = (unsigned char *)calloc((size_t)n, 1);
    if (rev == NULL || visited == NULL) {
        free(rev);
        free(visited);
        return;
    }

    int count = 0;

    /* Start with sink instruction itself */
    {
        const IRInstr *si = cfg->instrs[sink_instr];
        rev[count].instr_index = sink_instr;
        rev[count].pos = si->pos;
        ir_format_instr(si, sem, rev[count].text, sizeof(rev[count].text));
        snprintf(rev[count].note, sizeof(rev[count].note),
                 "reaches sink '%s'", si->callee ? si->callee : "sink");
        count++;
    }

    int cur = start_instr;
    while (cur >= 0 && cur < n && !visited[cur] && count < cap) {
        visited[cur] = 1;
        const IRInstr *ci = cfg->instrs[cur];
        rev[count].instr_index = cur;
        rev[count].pos = ci->pos;
        ir_format_instr(ci, sem, rev[count].text, sizeof(rev[count].text));

        if (ci->op == IR_CALL_INPUT) {
            snprintf(rev[count].note, sizeof(rev[count].note), "taint enters here");
            count++;
            break;
        } else if (ci->op == IR_CALL_SANITIZE) {
            snprintf(rev[count].note, sizeof(rev[count].note),
                     "partially sanitized by '%s'", ci->callee ? ci->callee : "sanitize");
        } else if (ci->op == IR_PC_PUSH) {
            snprintf(rev[count].note, sizeof(rev[count].note),
                     "implicit flow from branch condition");
        } else if (ci->op == IR_COPY) {
            snprintf(rev[count].note, sizeof(rev[count].note), "copied here");
        } else {
            snprintf(rev[count].note, sizeof(rev[count].note),
                     "propagates through '%s'", ir_op_name(ci->op));
        }
        count++;
        cur = origin_instr[cur];
    }

    /* Reverse into forward chronological order */
    v->steps = (TaintStep *)calloc((size_t)count, sizeof(TaintStep));
    if (v->steps != NULL) {
        for (int i = 0; i < count; ++i) {
            v->steps[i] = rev[count - 1 - i];
        }
        v->step_count = count;
    }

    free(visited);
    free(rev);
}

static void apply_block_transfer(const CFG *cfg, int block_idx, int num_symbols,
                                 unsigned *state_mask, int *state_origin,
                                 PCState *pc,
                                 int *instr_prev_origin,
                                 int record_diagnostics,
                                 const SemanticContext *sem,
                                 TaintResult *res)
{
    const BasicBlock *bb = &cfg->blocks[block_idx];
    for (int i = bb->first; i <= bb->last; ++i) {
        const IRInstr *ins = cfg->instrs[i];
        int dst = operand_slot(ins->result, num_symbols);
        int lslot = operand_slot(ins->left, num_symbols);
        int rslot = operand_slot(ins->right, num_symbols);

        unsigned lm = (lslot >= 0) ? state_mask[lslot] : TAINT_NONE;
        unsigned rm = (rslot >= 0) ? state_mask[rslot] : TAINT_NONE;
        int lo = (lslot >= 0) ? state_origin[lslot] : -1;
        int ro = (rslot >= 0) ? state_origin[rslot] : -1;

        switch (ins->op) {
            case IR_PC_PUSH:
                if (pc->depth < MAX_PC_DEPTH) {
                    pc->masks[pc->depth] = lm;
                    pc->origins[pc->depth] = (lm != TAINT_NONE) ? i : -1;
                    if (lm != TAINT_NONE && instr_prev_origin != NULL) {
                        instr_prev_origin[i] = lo;
                    }
                    pc->depth++;
                }
                break;

            case IR_PC_POP:
                if (pc->depth > 0) {
                    pc->depth--;
                }
                break;

            case IR_CALL_INPUT:
                if (dst >= 0) {
                    state_mask[dst] = ins->taint_mask;
                    state_origin[dst] = i;
                    if (instr_prev_origin != NULL) instr_prev_origin[i] = -1;
                }
                break;

            case IR_CALL_SANITIZE:
                if (record_diagnostics && (lm & ins->taint_mask) == 0) {
                    TaintWarning *arr = (TaintWarning *)realloc(
                        res->warnings, (size_t)(res->warning_count + 1) * sizeof(TaintWarning));
                    if (arr != NULL) {
                        res->warnings = arr;
                        TaintWarning *w = &res->warnings[res->warning_count++];
                        memset(w, 0, sizeof(*w));
                        w->sanitizer_name = ins->callee ? ins->callee : "sanitize";
                        w->pos = ins->pos;
                        w->instr_index = i;
                        w->checked_mask = ins->taint_mask;
                        char mbuf[64];
                        taint_format_mask(ins->taint_mask, mbuf, sizeof(mbuf));
                        snprintf(w->message, sizeof(w->message),
                                 "redundant '%s': argument is already clean for %s",
                                 w->sanitizer_name, mbuf);
                    }
                }
                if (dst >= 0) {
                    unsigned new_m = lm & ~ins->taint_mask;
                    state_mask[dst] = new_m;
                    if (new_m != TAINT_NONE) {
                        state_origin[dst] = i;
                        if (instr_prev_origin != NULL) instr_prev_origin[i] = lo;
                    } else {
                        state_origin[dst] = -1;
                    }
                }
                break;

            case IR_COPY:
                if (dst >= 0) {
                    unsigned pcm = pc_combined_mask(pc);
                    unsigned new_m = lm | pcm;
                    state_mask[dst] = new_m;
                    if (new_m != TAINT_NONE) {
                        state_origin[dst] = i;
                        int chosen = (lm != TAINT_NONE) ? lo : pc_first_origin(pc);
                        if (instr_prev_origin != NULL) instr_prev_origin[i] = chosen;
                    } else {
                        state_origin[dst] = -1;
                    }
                }
                break;

            case IR_NEG:
            case IR_NOT:
                if (dst >= 0) {
                    state_mask[dst] = lm;
                    if (lm != TAINT_NONE) {
                        state_origin[dst] = i;
                        if (instr_prev_origin != NULL) instr_prev_origin[i] = lo;
                    } else {
                        state_origin[dst] = -1;
                    }
                }
                break;

            case IR_ADD: case IR_SUB: case IR_MUL: case IR_DIV:
            case IR_EQ: case IR_NE: case IR_LT: case IR_LE:
            case IR_GT: case IR_GE: case IR_AND: case IR_OR:
                if (dst >= 0) {
                    unsigned new_m = lm | rm;
                    state_mask[dst] = new_m;
                    if (new_m != TAINT_NONE) {
                        state_origin[dst] = i;
                        int chosen = (lm != TAINT_NONE) ? lo : ro;
                        if (instr_prev_origin != NULL) instr_prev_origin[i] = chosen;
                    } else {
                        state_origin[dst] = -1;
                    }
                }
                break;

            case IR_CALL_SINK:
                if (record_diagnostics && (lm & ins->taint_mask) != 0) {
                    TaintViolation *arr = (TaintViolation *)realloc(
                        res->violations,
                        (size_t)(res->violation_count + 1) * sizeof(TaintViolation));
                    if (arr != NULL) {
                        res->violations = arr;
                        TaintViolation *v = &res->violations[res->violation_count++];
                        memset(v, 0, sizeof(*v));
                        v->sink_name = ins->callee ? ins->callee : "sink";
                        v->pos = ins->pos;
                        v->sink_instr_index = i;
                        v->leaked_mask = lm & ins->taint_mask;
                        build_leak_path(cfg, sem, lo, i, instr_prev_origin, v);
                    }
                }
                break;

            default:
                break;
        }
    }
}

int taint_analyze(const CFG *cfg, const IRProgram *ir, const SemanticContext *sem, TaintResult *res)
{
    memset(res, 0, sizeof(*res));
    if (cfg->block_count == 0) {
        return 0;
    }

    int num_symbols = (sem->next_symbol_id > 0) ? (int)(sem->next_symbol_id - 1) : 0;
    int num_temps = (ir->next_temp > 0) ? (int)(ir->next_temp - 1) : 0;
    int slot_count = num_symbols + num_temps;
    if (slot_count <= 0) {
        slot_count = 1;
    }

    int bcount = cfg->block_count;
    res->block_count = bcount;
    res->num_symbols = num_symbols;
    res->num_temps = num_temps;
    res->slot_count = slot_count;

    res->in_mask = (unsigned **)calloc((size_t)bcount, sizeof(unsigned *));
    res->out_mask = (unsigned **)calloc((size_t)bcount, sizeof(unsigned *));
    int **out_origin = (int **)calloc((size_t)bcount, sizeof(int *));
    PCState *out_pc = (PCState *)calloc((size_t)bcount, sizeof(PCState));
    int *instr_prev_origin = (int *)malloc((size_t)cfg->instr_count * sizeof(int));

    for (int i = 0; i < cfg->instr_count; ++i) {
        instr_prev_origin[i] = -1;
    }

    for (int b = 0; b < bcount; ++b) {
        res->in_mask[b] = (unsigned *)calloc((size_t)slot_count, sizeof(unsigned));
        res->out_mask[b] = (unsigned *)calloc((size_t)slot_count, sizeof(unsigned));
        out_origin[b] = (int *)malloc((size_t)slot_count * sizeof(int));
        for (int s = 0; s < slot_count; ++s) {
            out_origin[b][s] = -1;
        }
        for (int d = 0; d < MAX_PC_DEPTH; ++d) {
            out_pc[b].origins[d] = -1;
        }
    }

    unsigned *tmp_mask = (unsigned *)calloc((size_t)slot_count, sizeof(unsigned));
    int *tmp_origin = (int *)malloc((size_t)slot_count * sizeof(int));

    /* Simple FIFO worklist */
    int qcap = bcount * 4 + 16;
    int *worklist = (int *)malloc((size_t)qcap * sizeof(int));
    unsigned char *in_queue = (unsigned char *)calloc((size_t)bcount, 1);
    int qhead = 0, qtail = 0;

    for (int b = 0; b < bcount; ++b) {
        worklist[qtail++] = b;
        in_queue[b] = 1;
    }

    while (qhead != qtail) {
        int b = worklist[qhead];
        qhead = (qhead + 1) % qcap;
        in_queue[b] = 0;
        res->iterations++;

        const BasicBlock *bb = &cfg->blocks[b];
        for (int s = 0; s < slot_count; ++s) {
            tmp_mask[s] = TAINT_NONE;
            tmp_origin[s] = -1;
        }

        PCState tmp_pc;
        memset(&tmp_pc, 0, sizeof(tmp_pc));
        for (int d = 0; d < MAX_PC_DEPTH; ++d) tmp_pc.origins[d] = -1;

        /* Join IN(B) = union (bitwise OR) of OUT(P) over predecessors P */
        for (int p = 0; p < bb->pred_count; ++p) {
            int pred = bb->preds[p];
            for (int s = 0; s < slot_count; ++s) {
                unsigned pm = res->out_mask[pred][s];
                if (pm != TAINT_NONE) {
                    tmp_mask[s] |= pm;
                    if (tmp_origin[s] < 0) {
                        tmp_origin[s] = out_origin[pred][s];
                    }
                }
            }
            if (out_pc[pred].depth > tmp_pc.depth) {
                tmp_pc.depth = out_pc[pred].depth;
            }
            for (int d = 0; d < out_pc[pred].depth; ++d) {
                tmp_pc.masks[d] |= out_pc[pred].masks[d];
                if (tmp_pc.origins[d] < 0 && out_pc[pred].origins[d] >= 0) {
                    tmp_pc.origins[d] = out_pc[pred].origins[d];
                }
            }
        }

        memcpy(res->in_mask[b], tmp_mask, (size_t)slot_count * sizeof(unsigned));

        apply_block_transfer(cfg, b, num_symbols, tmp_mask, tmp_origin, &tmp_pc,
                             instr_prev_origin, 0, sem, res);

        /* Monotone join into OUT[B] ensures termination even with partial sanitizers in loops */
        int changed = 0;
        for (int s = 0; s < slot_count; ++s) {
            unsigned new_out = res->out_mask[b][s] | tmp_mask[s];
            if (new_out != res->out_mask[b][s]) {
                res->out_mask[b][s] = new_out;
                if (out_origin[b][s] < 0) {
                    out_origin[b][s] = tmp_origin[s];
                }
                changed = 1;
            } else if (res->out_mask[b][s] != TAINT_NONE && out_origin[b][s] < 0 && tmp_origin[s] >= 0) {
                out_origin[b][s] = tmp_origin[s];
            }
        }
        if (tmp_pc.depth > out_pc[b].depth) {
            out_pc[b].depth = tmp_pc.depth;
            changed = 1;
        }
        for (int d = 0; d < tmp_pc.depth; ++d) {
            unsigned new_pm = out_pc[b].masks[d] | tmp_pc.masks[d];
            if (new_pm != out_pc[b].masks[d]) {
                out_pc[b].masks[d] = new_pm;
                changed = 1;
            }
            if (out_pc[b].origins[d] < 0 && tmp_pc.origins[d] >= 0) {
                out_pc[b].origins[d] = tmp_pc.origins[d];
            }
        }

        if (changed) {
            for (int si = 0; si < bb->succ_count; ++si) {
                int succ = bb->succs[si];
                if (!in_queue[succ]) {
                    worklist[qtail] = succ;
                    qtail = (qtail + 1) % qcap;
                    in_queue[succ] = 1;
                }
            }
        }
    }

    /* Final pass after fixed point: record violations and redundant sanitize warnings */
    for (int b = 0; b < bcount; ++b) {
        const BasicBlock *bb = &cfg->blocks[b];
        PCState tmp_pc;
        memset(&tmp_pc, 0, sizeof(tmp_pc));
        for (int d = 0; d < MAX_PC_DEPTH; ++d) tmp_pc.origins[d] = -1;

        for (int s = 0; s < slot_count; ++s) {
            tmp_mask[s] = res->in_mask[b][s];
            tmp_origin[s] = -1;
        }
        for (int p = 0; p < bb->pred_count; ++p) {
            int pred = bb->preds[p];
            for (int s = 0; s < slot_count; ++s) {
                if (res->out_mask[pred][s] != TAINT_NONE && tmp_origin[s] < 0) {
                    tmp_origin[s] = out_origin[pred][s];
                }
            }
            if (out_pc[pred].depth > tmp_pc.depth) {
                tmp_pc.depth = out_pc[pred].depth;
            }
            for (int d = 0; d < out_pc[pred].depth; ++d) {
                tmp_pc.masks[d] |= out_pc[pred].masks[d];
                if (tmp_pc.origins[d] < 0 && out_pc[pred].origins[d] >= 0) {
                    tmp_pc.origins[d] = out_pc[pred].origins[d];
                }
            }
        }
        apply_block_transfer(cfg, b, num_symbols, tmp_mask, tmp_origin, &tmp_pc,
                             instr_prev_origin, 1, sem, res);
    }

    for (int b = 0; b < bcount; ++b) {
        free(out_origin[b]);
    }
    free(out_origin);
    free(out_pc);
    free(instr_prev_origin);
    free(tmp_mask);
    free(tmp_origin);
    free(worklist);
    free(in_queue);

    return res->violation_count;
}

void taint_free(TaintResult *res)
{
    for (int b = 0; b < res->block_count; ++b) {
        free(res->in_mask[b]);
        free(res->out_mask[b]);
    }
    free(res->in_mask);
    free(res->out_mask);

    for (int i = 0; i < res->violation_count; ++i) {
        free(res->violations[i].steps);
    }
    free(res->violations);
    free(res->warnings);
    memset(res, 0, sizeof(*res));
}

void taint_print_report(const TaintResult *res, FILE *out)
{
    for (int i = 0; i < res->warning_count; ++i) {
        const TaintWarning *w = &res->warnings[i];
        fprintf(out, "warning @ %d:%d: %s\n", w->pos.line, w->pos.column, w->message);
    }

    for (int i = 0; i < res->violation_count; ++i) {
        const TaintViolation *v = &res->violations[i];
        char mbuf[64];
        taint_format_mask(v->leaked_mask, mbuf, sizeof(mbuf));
        fprintf(out, "taint error @ %d:%d: tainted value (%s) reaches sink '%s'\n",
                v->pos.line, v->pos.column, mbuf, v->sink_name);
        for (int s = 0; s < v->step_count; ++s) {
            const TaintStep *st = &v->steps[s];
            fprintf(out, "  line %d: %-28s <- %s\n",
                    st->pos.line, st->text, st->note);
        }
    }
}

static void json_escape(const char *s, FILE *out)
{
    fputc('"', out);
    for (const char *p = s; p != NULL && *p != '\0'; ++p) {
        switch (*p) {
            case '"':  fputs("\\\"", out); break;
            case '\\': fputs("\\\\", out); break;
            case '\n': fputs("\\n", out); break;
            case '\r': fputs("\\r", out); break;
            case '\t': fputs("\\t", out); break;
            default:   fputc(*p, out); break;
        }
    }
    fputc('"', out);
}

static void dump_taint_set_json(const unsigned *set, int slot_count, int num_symbols,
                                const SemanticContext *sem, FILE *out)
{
    fputc('{', out);
    int first = 1;
    for (int s = 0; s < slot_count; ++s) {
        if (set[s] == TAINT_NONE) {
            continue;
        }
        char name[64], mask_str[64];
        slot_name(s, num_symbols, sem, name, sizeof(name));
        taint_format_mask(set[s], mask_str, sizeof(mask_str));
        if (!first) fputs(", ", out);
        first = 0;
        json_escape(name, out);
        fputs(": ", out);
        json_escape(mask_str, out);
    }
    fputc('}', out);
}

void taint_dump_json(const CFG *cfg, const IRProgram *ir, const SemanticContext *sem,
                     const TaintResult *res, const char *filename, FILE *out)
{
    (void)ir;
    fputs("{\n", out);
    fputs("  \"file\": ", out);
    json_escape(filename ? filename : "<stdin>", out);
    fprintf(out, ",\n  \"iterations\": %d,\n", res->iterations);

    /* Blocks */
    fputs("  \"blocks\": [\n", out);
    char line[256];
    for (int b = 0; b < cfg->block_count; ++b) {
        const BasicBlock *bb = &cfg->blocks[b];
        fprintf(out, "    {\n      \"id\": \"B%d\",\n      \"first\": %d,\n      \"last\": %d,\n",
                bb->id, bb->first, bb->last);

        fputs("      \"preds\": [", out);
        for (int p = 0; p < bb->pred_count; ++p) {
            if (p > 0) fputs(", ", out);
            fprintf(out, "\"B%d\"", cfg->blocks[bb->preds[p]].id);
        }
        fputs("],\n", out);

        fputs("      \"succs\": [", out);
        for (int s = 0; s < bb->succ_count; ++s) {
            if (s > 0) fputs(", ", out);
            fprintf(out, "\"B%d\"", cfg->blocks[bb->succs[s]].id);
        }
        fputs("],\n", out);

        fputs("      \"instrs\": [\n", out);
        for (int i = bb->first; i <= bb->last; ++i) {
            ir_format_instr(cfg->instrs[i], sem, line, sizeof(line));
            fprintf(out, "        {\"index\": %d, \"line\": %d, \"text\": ",
                    i, cfg->instrs[i]->pos.line);
            json_escape(line, out);
            fputc('}', out);
            if (i < bb->last) fputc(',', out);
            fputc('\n', out);
        }
        fputs("      ],\n", out);

        fputs("      \"taint_in\": ", out);
        dump_taint_set_json(res->in_mask[b], res->slot_count, res->num_symbols, sem, out);
        fputs(",\n      \"taint_out\": ", out);
        dump_taint_set_json(res->out_mask[b], res->slot_count, res->num_symbols, sem, out);
        fputs("\n    }", out);
        if (b + 1 < cfg->block_count) fputc(',', out);
        fputc('\n', out);
    }
    fputs("  ],\n", out);

    /* Warnings */
    fputs("  \"warnings\": [\n", out);
    for (int i = 0; i < res->warning_count; ++i) {
        const TaintWarning *w = &res->warnings[i];
        fprintf(out, "    {\"line\": %d, \"column\": %d, \"instr\": %d, \"message\": ",
                w->pos.line, w->pos.column, w->instr_index);
        json_escape(w->message, out);
        fputc('}', out);
        if (i + 1 < res->warning_count) fputc(',', out);
        fputc('\n', out);
    }
    fputs("  ],\n", out);

    /* Violations */
    fputs("  \"violations\": [\n", out);
    for (int i = 0; i < res->violation_count; ++i) {
        const TaintViolation *v = &res->violations[i];
        char mbuf[64];
        taint_format_mask(v->leaked_mask, mbuf, sizeof(mbuf));
        fprintf(out, "    {\n      \"sink\": ");
        json_escape(v->sink_name, out);
        fprintf(out, ",\n      \"line\": %d,\n      \"column\": %d,\n      \"sink_instr\": %d,\n      \"kinds\": ",
                v->pos.line, v->pos.column, v->sink_instr_index);
        json_escape(mbuf, out);
        fputs(",\n      \"path\": [\n", out);
        for (int s = 0; s < v->step_count; ++s) {
            const TaintStep *st = &v->steps[s];
            fprintf(out, "        {\"instr\": %d, \"line\": %d, \"text\": ",
                    st->instr_index, st->pos.line);
            json_escape(st->text, out);
            fputs(", \"note\": ", out);
            json_escape(st->note, out);
            fputc('}', out);
            if (s + 1 < v->step_count) fputc(',', out);
            fputc('\n', out);
        }
        fputs("      ]\n    }", out);
        if (i + 1 < res->violation_count) fputc(',', out);
        fputc('\n', out);
    }
    fputs("  ]\n}\n", out);
}
