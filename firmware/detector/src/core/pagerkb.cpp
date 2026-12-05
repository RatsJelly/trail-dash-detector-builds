// fw 2.91: see pagerkb.h.
#include "pagerkb.h"
namespace PagerKb {
// normal, Shift, Sym for keys 1-31; 0 = none. 20 Enter (Sym: Tab), 21 Sym, 29 Shift, 30 Backspace (Sym: Esc), 31 Space
static const char MAP[31][3] = {
    {'q','Q','1'}, {'w','W','2'}, {'e','E','3'}, {'r','R','4'}, {'t','T','5'}, {'y','Y','6'}, {'u','U','7'}, {'i','I','8'}, {'o','O','9'}, {'p','P','0'},
    {'a','A','*'}, {'s','S','/'}, {'d','D','+'}, {'f','F','-'}, {'g','G','='}, {'h','H',':'}, {'j','J','\''}, {'k','K','"'}, {'l','L','@'}, {K_ENTER, K_ENTER, K_TAB},
    {0,0,0}, {'z','Z','_'}, {'x','X','$'}, {'c','C',';'}, {'v','V','?'}, {'b','B','!'}, {'n','N',','}, {'m','M','.'}, {0,0,0}, {K_BACK, K_BACK, K_ESC},
    {' ',' ',' '} };
uint8_t press(uint8_t key, uint8_t& mods) {
    if (key < 1 || key > 31) return 0;
    if (key == 21) { mods ^= SYM; return 0; }
    if (key == 29) { mods ^= SHIFT; return 0; }
    const char* e = MAP[key - 1];
    const uint8_t out = (uint8_t)(mods & SYM ? e[2] : mods & SHIFT ? e[1] : e[0]);
    mods = 0;
    return out;
}
}
