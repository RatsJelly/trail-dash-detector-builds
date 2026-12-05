#include "gauges.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

namespace Gauges {

bool validId(const char* s, size_t len) {
    if (!s || len == 0 || len >= (size_t)ID) return false;
    for (size_t i = 0; i < len; i++) {
        const char c = s[i];
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '_')) return false;
    }
    return true;
}

// copies [b, e) into out (cut to fit, trimmed of spaces at the ends)
static void copyCut(char* out, size_t n, const char* b, const char* e) {
    while (b < e && *b == ' ') b++;
    while (e > b && e[-1] == ' ') e--;
    size_t l = (size_t)(e - b); if (l >= n) l = n - 1;
    memcpy(out, b, l); out[l] = 0;
}

bool List::add(const char* payload) {
    if (!payload) return false;
    char* end;
    const long part = strtol(payload, &end, 10);
    if (end == payload || *end != '/') return false;
    const char* q = end + 1;
    const long of = strtol(q, &end, 10);
    if (end == q || part < 1 || of < 1 || part > of || of > 32) return false;
    if (part == 1) { n = 0; complete = false; parts = (int)of; got = 0; }
    else if (parts != (int)of || got != (int)part - 1 || complete) return false;   // out of order or another list
    got = (int)part;
    const char* p = end; while (*p == ' ') p++;
    while (*p) {
        const char* itemEnd = strchr(p, '|'); if (!itemEnd) itemEnd = p + strlen(p);
        // id,label,unit
        const char* c1 = (const char*)memchr(p, ',', (size_t)(itemEnd - p));
        const char* idEnd = c1 ? c1 : itemEnd;
        const char* ib = p; while (ib < idEnd && *ib == ' ') ib++;
        const char* ie = idEnd; while (ie > ib && ie[-1] == ' ') ie--;
        if (n < MAX && validId(ib, (size_t)(ie - ib))) {
            Item& it = items[n];
            copyCut(it.id, sizeof it.id, ib, ie);
            const char* lb = c1 ? c1 + 1 : itemEnd;
            const char* c2 = lb < itemEnd ? (const char*)memchr(lb, ',', (size_t)(itemEnd - lb)) : nullptr;
            copyCut(it.label, sizeof it.label, lb, c2 ? c2 : itemEnd);
            if (!it.label[0]) snprintf(it.label, sizeof it.label, "%.13s", it.id);   // (cut to fit)
            if (c2) copyCut(it.unit, sizeof it.unit, c2 + 1, itemEnd); else it.unit[0] = 0;
            n++;
        }
        p = *itemEnd ? itemEnd + 1 : itemEnd;
    }
    if (got == parts) complete = true;
    return complete;
}

int List::find(const char* id) const {
    if (!id || !id[0]) return -1;
    for (int i = 0; i < n; i++) if (!strcmp(items[i].id, id)) return i;
    return -1;
}

int List::findLabel(const char* label) const {
    if (!label || !label[0]) return -1;
    for (int i = 0; i < n; i++) if (!strncmp(items[i].label, label, LABEL - 1)) return i;
    return -1;
}

int picksParse(const char* saved, char picks[4][ID]) {
    for (int i = 0; i < 4; i++) picks[i][0] = 0;
    if (!saved) return 0;
    int set = 0; const char* p = saved;
    for (int i = 0; i < 4 && p; i++) {
        const char* e = strchr(p, ','); const size_t l = e ? (size_t)(e - p) : strlen(p);
        if (validId(p, l)) { memcpy(picks[i], p, l); picks[i][l] = 0; set++; }
        p = e ? e + 1 : nullptr;
    }
    return set;
}

void picksSave(char* out, size_t n, const char picks[4][ID]) {
    snprintf(out, n, "%s,%s,%s,%s", picks[0], picks[1], picks[2], picks[3]);
}

void picksFormat(char* out, size_t n, const char picks[4][ID]) {
    snprintf(out, n, "TDD1,picks,%s,%s,%s,%s", picks[0], picks[1], picks[2], picks[3]);
}

}  // namespace Gauges
