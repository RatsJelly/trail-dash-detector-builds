// fw 2.6: see status.h. Row 5 (how long ago) moves aside for the mesh status in phase 2.
#include "status.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>

void statusLines(const StatusIn& in, char out[6][22], int page) {
    const int n = 22;
    for (int r = 0; r < 6; r++) out[r][0] = 0;
    if (page == 1) {   // fw 2.17: the latest finds
        snprintf(out[0], n, "Heard nearby");   // fw 2.39 (owner): the app's words on this screen too
        int k = 0;
        for (int i = 0; i < 5; i++) if (in.recent[i] && in.recent[i][0]) snprintf(out[1 + k++], n, "%s", in.recent[i]);
        if (!k) snprintf(out[1], n, "Nothing yet");
        return;
    }
    if (page == 2) {   // fw 2.17: the LoRa radio (Heltec V4)
        snprintf(out[0], n, "LoRa listening");
        if (in.lora < 0) { snprintf(out[1], n, "Not on this board"); return; }
        if (in.lora == 0) { snprintf(out[1], n, "Radio not found"); return; }
        snprintf(out[1], n, "Meshtastic: %lu", (unsigned long)in.loraMesh);
        snprintf(out[2], n, "MeshCore: %lu", (unsigned long)in.loraCore);
        snprintf(out[3], n, "LoRaWAN: %lu", (unsigned long)in.loraWan);
        snprintf(out[4], n, "900 MHz: %s", in.jam ? "jamming" : "normal");
        snprintf(out[5], n, "FPV drone link: %s", in.fpv ? "heard" : "none");
        return;
    }
    if (statusKind(page, in.msgs) == 5) {   // fw 2.91: the newest texts heard
        snprintf(out[0], n, "Messages%s", in.msgUnread ? " (new)" : "");
        if (!in.msgN) { snprintf(out[2], n, "No messages yet"); return; }
        for (int i = 0; i < 2 && i < in.msgN; i++) {
            snprintf(out[1 + i * 2], n, "%.12s %s", in.msgWho[i] ? in.msgWho[i] : "?", in.msgAgo[i] ? in.msgAgo[i] : "");
            snprintf(out[2 + i * 2], n, "%.21s", in.msgText[i] ? in.msgText[i] : "");
        }
        snprintf(out[5], n, "Reply in Trail Dash");
        return;
    }
    if (page >= 4 && in.scan) {   // fw 2.66: NFC & IR (the T-Embed CC1101)
        snprintf(out[0], n, "NFC & IR scan");
        if (in.scan & 1) {
            snprintf(out[1], n, "%s", in.nfcAgoS < 0 ? "Card: none yet" : in.nfcType ? in.nfcType : "Card");
            if (in.nfcAgoS >= 0) snprintf(out[2], n, "ID %s", in.nfcUid ? in.nfcUid : "-");
        }
        if (in.scan & 2) snprintf(out[3], n, "%s", in.irAgoS < 0 ? "Remote: none yet" : in.ir ? in.ir : "Remote");
        snprintf(out[5], n, "%s", (in.scan & 1) ? "Hold a card to back" : "Point a remote at it");
        return;
    }
    if (page == 3) {   // fw 2.17: this detector
        snprintf(out[0], n, "This detector");
        snprintf(out[1], n, "%s", in.id ? in.id : "");
        snprintf(out[2], n, "Firmware %s", in.fw ? in.fw : "?");
        snprintf(out[3], n, "Up %luh %lum", (unsigned long)(in.upS / 3600), (unsigned long)(in.upS / 60 % 60));
        snprintf(out[4], n, "PRG: press next page");
        snprintf(out[5], n, "Hold 1 s: screen off");
        return;
    }
    snprintf(out[0], n, "Dash Detector %s%s", in.fw && isalpha((unsigned char)in.fw[0]) ? "" : "v", in.fw ? in.fw : "?");   // D0.01: no "v" before a letter
    snprintf(out[1], n, "Phone: %s", in.phone ? "connected" : "not connected");
    snprintf(out[2], n, "Heard %lu  Alerts %lu", (unsigned long)in.total, (unsigned long)in.alerts);
    const bool any = in.lastKind && in.lastKind[0];
    // the app's full name for the kind; "Last: " only when it still fits on the line
    if (!any) snprintf(out[3], n, "Last: none");
    else if (strlen(in.lastKind) + 6 <= 21) snprintf(out[3], n, "Last: %s", in.lastKind);
    else snprintf(out[3], n, "%s", in.lastKind);
    // fw 2.39 (owner: "simple words like near or far"): how close the newest find is, in the app's words: beside its
    // detail when both fit, on its own when there's no detail, else with "ago" on the last row
    const char* sig = any && in.lastSignal && in.lastSignal[0] ? in.lastSignal : nullptr;
    const char* det = any && in.lastDetail ? in.lastDetail : "";
    bool sigShown = false;
    if (sig && !det[0]) { snprintf(out[4], n, "%s", sig); sigShown = true; }
    else if (sig && strlen(sig) + 2 + strlen(det) <= 21) { snprintf(out[4], n, "%s, %s", sig, det); sigShown = true; }
    else snprintf(out[4], n, "%s", det);
    if (in.mesh >= 0) {   // fw 2.7: row 5 shows the Meshtastic link instead of "ago"
        static const char* const HINT[] = { "Mesh: not connected", "Mesh: connecting", "Mesh: no data (wires)", "Mesh: check mode/baud",
                                            "Mesh: no config yet" };   // fw 2.9: what to check on the 4 wires
        if (in.mesh == 0) snprintf(out[5], n, "%s", HINT[in.meshHint < 5 ? in.meshHint : 0]);
        else if (in.meshUnread) snprintf(out[5], n, "Mesh: %u nodes, %u new", (unsigned)in.meshNodes, (unsigned)in.meshUnread);
        else snprintf(out[5], n, "Mesh: %u nodes", (unsigned)in.meshNodes);
    }
    else if (!any) out[5][0] = 0;
    else {
        char ago[12];
        if (in.lastAgoS < 60) snprintf(ago, sizeof ago, "%lus ago", (unsigned long)in.lastAgoS);
        else if (in.lastAgoS < 3600) snprintf(ago, sizeof ago, "%lum ago", (unsigned long)(in.lastAgoS / 60));
        else snprintf(ago, sizeof ago, "%luh ago", (unsigned long)(in.lastAgoS / 3600));
        if (sig && !sigShown) snprintf(out[5], n, "%s, %s", sig, ago); else snprintf(out[5], n, "%s", ago);
    }
}
