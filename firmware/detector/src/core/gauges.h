// fw 2.2 (owner: one Dash page of 4 gauges, picked on the board, readings from the app): the app's list of gauges
// and the board's four picks. No I/O here: main.cpp draws, saves and sends.
#pragma once
#include <stddef.h>

namespace Gauges {

constexpr int MAX = 64;     // gauges kept from the app's list
constexpr int ID = 16;      // id: up to 15 of A-Z a-z 0-9 . _
constexpr int LABEL = 14;   // label: up to 13 characters (cut to fit)
constexpr int UNIT = 6;     // unit: up to 5

struct Item { char id[ID]; char label[LABEL]; char unit[UNIT]; };

/** The app's gauge list, sent in parts: "GLIST <part>/<parts> <id>,<label>,<unit>|...". Part 1 starts a new list;
 *  each later part must follow in order and belong to the same number of parts, or it is ignored. */
struct List {
    Item items[MAX];
    int n = 0;
    bool complete = false;
    /** The text after "GLIST ". True once the last part has arrived. */
    bool add(const char* payload);
    /** Index of the gauge with this id, or -1. */
    int find(const char* id) const;
    /** Index of the first gauge with this label (as the app's DASH4 names it), or -1. */
    int findLabel(const char* label) const;
 private:
    int parts = 0, got = 0;
};

/** A valid gauge id: 1-15 of A-Z a-z 0-9 . _ */
bool validId(const char* s, size_t len);

/** Reads the saved picks "a,b,,d" into four slots (empty = none; invalid ids dropped). Returns how many are set. */
int picksParse(const char* saved, char picks[4][ID]);
/** The saved form "a,b,,d". */
void picksSave(char* out, size_t n, const char picks[4][ID]);
/** The line to the phone: "TDD1,picks,a,b,,d". */
void picksFormat(char* out, size_t n, const char picks[4][ID]);

}  // namespace Gauges
