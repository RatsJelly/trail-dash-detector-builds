// fw 2.55 (owner: "make the output on the v4 and all the devices more presentable. Focus on v4 with the small screen"):
// the designed 128x64 pages for every mono status screen (the Heltec V4 / V3 OLED, the Tracker, T-Embed, T-Beam and
// T3-S3 screens, add-on OLEDs and add-on colour panels, which all show the same buffer). A title bar with status icons
// and page dots, big counts, the newest find, and lists with values lined up on the right. Words are the app's.
#pragma once
#include <stdint.h>
#include "status.h"
void uiStatus(const StatusIn& in, int page);                      // pages 0-3 (STATUS_PAGES), as statusLines
void uiBoot(const char* fw);                                      // the start screen
enum class UiSos : uint8_t { ASK_SEND, ASK_CANCEL, ACTIVE };
void uiSos(UiSos s, const char* status);                          // the SOS question or state
void uiNotice(const char* title, const char* l1, const char* l2 = nullptr, const char* l3 = nullptr);   // a short message
int uiBattPct(uint32_t mV);                                       // a single-cell LiPo's charge (the app's table; -1 under 2.5 V)
// 0.0.17b (owner, Dec 4 10:19-10:57 AM): the one-button menu (core/oledmenu.h says where it is). A strip of icons
// down the left: Front, Nearby, LoRa, [Messages], [Scan], Menu, Power.
constexpr int UI_MENU_ITEMS = 5;   // SOS, Camp watch, Fleet position, Pair a phone, Forget phone (0.0.31b)
void uiSetKnob(bool knob);                                         // a knob board: "Press" selects, "Turn" moves
void uiMenu(int sel, bool campOn, bool fleetPosOn);
void uiMenuStop(const StatusIn& in, int sel, bool campOn, bool fleetPosOn, bool claimed = true);   // 0.0.31b: the menu itself
void uiForgetAsk();   // 0.0.31b
void uiPowerPage(const StatusIn& in, int sel);
void uiControlsToast();
void uiNoPhone(int sel = 1);   // 0.0.21b: 0 Ok, 1 Pair now
void uiSosAsk();
void uiPairing(int secsLeft, const char* code, const char* id = nullptr);
void uiNearList(const StatusIn& in, int sel);
void uiNearDetail(const StatusIn& in, int i);
void uiMsgList(const StatusIn& in, int sel);
void uiMsgOpen(const StatusIn& in, int i, int skip);
