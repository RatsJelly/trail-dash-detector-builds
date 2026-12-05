#pragma once
#include <Arduino.h>
#include "fontw.h"
enum { TL_DATUM=0, TC_DATUM, TR_DATUM, ML_DATUM, MC_DATUM, MR_DATUM, BL_DATUM, BC_DATUM, BR_DATUM };
#define TFT_BLACK 0x0000
#define TFT_WHITE 0xFFFF
#define TFT_RED 0xF800
#define TFT_DARKGREY 0x7BEF
extern FILE* simOut;
namespace lgfx { struct touch_point_t { int16_t x = 0, y = 0; uint16_t size = 0, id = 0; }; }
struct TFT_eSPI {
  uint16_t fg=0xFFFF, bg=0; int datum=0;
  void init(){} void setRotation(int){}
  uint16_t color565(uint8_t r,uint8_t g,uint8_t b){ return ((r&0xF8)<<8)|((g&0xFC)<<3)|(b>>3); }
  void setTextColor(uint16_t f, uint16_t b){ fg=f; bg=b; } void setTextColor(uint16_t f){ fg=f; }
  void setTextDatum(int d){ datum=d; } void setTextPadding(uint16_t p){ fprintf(simOut,"pad %u\n",p); }
  int16_t textWidth(const char* s, uint8_t f){ int w=0; for(;*s;s++) w+=FW[f&7][(uint8_t)*s & 127]; return w; }
  void fillScreen(uint16_t c){ fprintf(simOut,"fillRect 0 0 %d %d %u\n",TD_UI_W,TD_UI_H,c); }
  void fillRect(int x,int y,int w,int h,uint16_t c){ fprintf(simOut,"fillRect %d %d %d %d %u\n",x,y,w,h,c); }
  void drawRect(int x,int y,int w,int h,uint16_t c){ fprintf(simOut,"drawRect %d %d %d %d %u\n",x,y,w,h,c); }
  void drawFastHLine(int x,int y,int w,uint16_t c){ fillRect(x,y,w,1,c); }
  void drawFastVLine(int x,int y,int h,uint16_t c){ fillRect(x,y,1,h,c); }
  void drawLine(int a,int b,int c2,int d,uint16_t c){ fprintf(simOut,"line %d %d %d %d %u\n",a,b,c2,d,c); }
  void drawCircle(int x,int y,int r,uint16_t c){ fprintf(simOut,"circle %d %d %d %u\n",x,y,r,c); }
  void fillCircle(int x,int y,int r,uint16_t c){ fprintf(simOut,"fcircle %d %d %d %u\n",x,y,r,c); }
  void fillRoundRect(int x,int y,int w,int h,int r,uint16_t c){ fprintf(simOut,"frrect %d %d %d %d %d %u\n",x,y,w,h,r,c); }
  void drawRoundRect(int x,int y,int w,int h,int r,uint16_t c){ fprintf(simOut,"rrect %d %d %d %d %d %u\n",x,y,w,h,r,c); }
  void drawTriangle(int a,int b,int c2,int d,int e,int f,uint16_t c){ drawLine(a,b,c2,d,c); drawLine(c2,d,e,f,c); drawLine(e,f,a,b,c); }
  void drawPixel(int x,int y,uint16_t c){ fillRect(x,y,1,1,c); }
  void fillTriangle(int a,int b,int c2,int d,int e,int f,uint16_t c){ fprintf(simOut,"tri %d %d %d %d %d %d %u\n",a,b,c2,d,e,f,c); }
  void fillSmoothRoundRect(int x,int y,int w,int h,int r,uint16_t c,uint16_t=0){ fillRoundRect(x,y,w,h,r,c); }
  void fillSmoothCircle(int x,int y,int r,uint16_t c,uint16_t=0){ fillCircle(x,y,r,c); }
  void drawArc(int x,int y,int r,int ir,uint32_t s,uint32_t e,uint16_t fg_,uint16_t bg_,bool sm=true){ fprintf(simOut,"arc %d %d %d %d %u %u %u\n",x,y,r,ir,s,e,fg_); }
  void drawSmoothArc(int x,int y,int r,int ir,uint32_t s,uint32_t e,uint16_t fg_,uint16_t bg_,bool rc=false){ drawArc(x,y,r,ir,s,e,fg_,bg_); }
  int16_t drawString(const char* s,int x,int y,uint8_t f){ fprintf(simOut,"text %d %d %d %d %u\t%s\n",x,y,f,datum,fg,s); return textWidth(s,f); }
  int getTouchRaw(lgfx::touch_point_t*, int=1){ return 0; }   // fw 2.4: capacitive boards (no touches in the sim)
};
