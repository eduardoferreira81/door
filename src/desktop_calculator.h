#ifndef DOOR_CALCULATOR_H
#define DOOR_CALCULATOR_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    int64_t value, lhs;
    char op;
    bool entering, error;
} DoorCalculator;

enum { DOOR_CALC_LIMIT = 999999999 };
static inline void door_calc_reset(DoorCalculator *c) {
    c->value = c->lhs = 0;
    c->op = 0;
    c->entering = c->error = false;
}

static inline bool door_calc_key(DoorCalculator *c, int key) {
    if (key == 'c' || key == 'C') { door_calc_reset(c); return true; }
    if (key >= '0' && key <= '9') {
        if (c->error) door_calc_reset(c);
        const int64_t next = (c->entering ? c->value * 10 : 0) + key - '0';
        if (next > DOOR_CALC_LIMIT) return false;
        c->value = next;
        c->entering = true;
        return true;
    }
    if (key == '\b') {
        if (!c->entering) return false;
        c->value /= 10;
        return true;
    }
    const bool equals = key == '=' || key == '\r';
    if (c->error || (!equals && key != '+' && key != '-' && key != '*' && key != '/'))
        return false;
    if (c->op && c->entering) {
        const int64_t a = c->lhs, b = c->value;
        int64_t result = 0; /* Operands are bounded to nine digits. */
        switch (c->op) {
        case '+': result = a + b; break;
        case '-': result = a - b; break;
        case '*': result = a * b; break;
        case '/': if (b) result = a / b; else c->error = true; break;
        }
        if (result > DOOR_CALC_LIMIT || result < -DOOR_CALC_LIMIT) c->error = true;
        c->value = c->error ? 0 : result;
    }
    if (equals && !c->entering && c->op) c->value = c->lhs;
    c->lhs = c->value;
    c->entering = false;
    c->op = equals || c->error ? 0 : (char)key;
    return true;
}

/* At most sign + nine digits + terminator, or "Erro". */
static inline void door_calc_text(const DoorCalculator *c, char out[12]) {
    if (c->error) { out[0]='E'; out[1]='r'; out[2]='r'; out[3]='o'; out[4]=0; return; }
    int64_t n = c->value;
    unsigned a = 0, b = 0;
    char reversed[9];
    if (n < 0) { out[a++] = '-'; n = -n; }
    do { reversed[b++] = (char)('0' + n % 10); n /= 10; } while (n);
    while (b) out[a++] = reversed[--b];
    out[a] = 0;
}
#endif
