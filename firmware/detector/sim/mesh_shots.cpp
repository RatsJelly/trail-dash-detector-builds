// fw 2.49: renders the Mesh tab (messages, nodes, map) to out/<prefix>mesh_*.ops for render.py (fw 2.90: the T-Deck Plus
// and the Heltec V4 touch kit, with conversations, replies, the pop-up keyboard and the sheets).
#include <Arduino.h>
uint32_t simMs = 3600000; SerialT Serial; FILE* simOut = stdout; int simHistFiles; unsigned long long simHistBytes;
#include <WiFi.h>
#include <SD.h>
WiFiT WiFi; SDT SD;
#include "main.cpp"
#ifndef SHOT_PREFIX
#define SHOT_PREFIX ""
#endif
static void shot(const char* name) { char p[128]; snprintf(p, sizeof p, "out/%s%s.ops", SHOT_PREFIX, name); detectFull = true; simOut = fopen(p, "w"); draw(); fclose(simOut); }
int main() {
    ui::init();
    page = Page::MESH; over = Over::NONE;
    meshpg::view = 0; shot("mesh_empty");
    const uint32_t t = simMs;
    meshUi.name(0xa1b2c3d4, "Base Camp", "BASE", t - 900000); meshUi.pos(0xa1b2c3d4, 44.4280, -110.5885, t - 900000);
    meshUi.name(0x0badf00d, "Ridge Truck", "RDG", t - 120000); meshUi.pos(0x0badf00d, 44.4402, -110.5701, t - 120000);
    meshUi.heard(0x0badf00d, -84, t - 120000); meshUi.heard(0xa1b2c3d4, -101, t - 900000);
    meshUi.heard(0x12345678, -95, t - 40000);
    meshUi.addMsg(0xa1b2c3d4, 0xFFFFFFFF, 0, -101, t - 840000, false, "Made it to camp. Water is running at the spring.", 0x101);
    meshUi.addMsg(0x0badf00d, 0xFFFFFFFF, 0, -84, t - 300000, false, "Coming down the ridge road now, about 20 minutes out.", 0x102);
    meshUi.addMsg(1, 0xFFFFFFFF, 0, 0, t - 240000, true, "Copy. We'll have the fire going.", 0x103, 0x102);
    meshUi.addMsg(0x0badf00d, 0xFFFFFFFF, 1, -84, t - 60000, false, "Gate is closed at the fork, taking the long way.", 0x104);
    meshUi.addMsg(0x0badf00d, 1, MeshUi::DM, -84, t - 30000, false, "Bring the spare strap?", 0x105);
    snprintf(meshpg::draft, sizeof meshpg::draft, "Sounds good, see you soon");
    phoneLat = 44.4215; phoneLon = -110.5790; phonePosAt = t - 30000;
    shot("mesh_messages");
    {   // fw 2.50 (Detector Gemini 40): a keystroke redraws only the compose row
        meshpg::key('!'); shot("mesh_typing");
        meshpg::key('?'); detectFull = false; char p[128]; snprintf(p, sizeof p, "out/%smesh_typing2.ops", SHOT_PREFIX); simOut = fopen(p, "w"); draw(); fclose(simOut);
        FILE* f = fopen(p, "r"); char l[160]; bool body = false;
        while (fgets(l, sizeof l, f)) if (strncmp(l, "fillRect 0 56 ", 14) == 0) body = true;
        fclose(f);
        if (body) { printf("FAIL mesh_typing: the whole page was redrawn for one key\n"); return 1; }
    }
    meshpg::kbOpen = true; shot("mesh_keyboard");   // the touch kit's pop-up keyboard (the T-Deck types on its own)
    meshpg::kbOpen = false; meshpg::replyTo = 0x102; shot("mesh_reply");
    meshpg::replyTo = 0; meshpg::sheet = meshpg::Sheet::MSG; meshpg::selId = 0x102; meshpg::selFrom = 0x0badf00d; shot("mesh_sheet_msg");
    meshpg::sheet = meshpg::Sheet::CONVS; shot("mesh_sheet_convs");
    meshpg::sheet = meshpg::Sheet::LOC; shot("mesh_sheet_loc");
    meshpg::sheet = meshpg::Sheet::NONE; meshpg::conv.ch = MeshUi::DM; meshpg::conv.peer = 0x0badf00d; shot("mesh_dm");
    meshpg::conv = MeshUi::Conv();
    meshpg::view = 1; shot("mesh_nodes");
    meshpg::view = 2; shot("mesh_map");
    page = Page::DETECT; meshUi.unread = 3; shot("mesh_detect_tab");
    return 0;
}
