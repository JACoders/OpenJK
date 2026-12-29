#include "qcommon/q_shared.h"
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
static void check(const char *text, unsigned int cp, int expected) {
 int n=0; assert(Q_UTF8_ReadCharFromString(text,&n)==cp); assert(n==expected);
}
int main(void) {
 unsigned int cp; char text[5]; int n;
 check("A",65,1); check("\xD0\xAF",0x42F,2); check("\xE4\xB8\xAD",0x4E2D,3); check("\xF0\x9F\x98\x80",0x1F600,4);
 check("\xC0\xAF",0xC0,1); check("\xED\xA0\x80",0xED,1); check("\xF4\x90\x80\x80",0xF4,1);
 check("\xE2",0xE2,1); check("\xE2\x82",0xE2,1); check("\xF0\x9F\x98",0xF0,1); check("\xFF",255,1);
 for(cp=1;cp<=0x10FFFF;cp++) {
  if(cp>=0xD800 && cp<=0xDFFF) continue;
  n=Q_UTF8_Encode(cp,text); assert(n>=1&&n<=4); text[n]=0; check(text,cp,n); assert(Q_UTF8_LengthFromLeadByte((byte)text[0])==n);
 }
 n=Q_UTF8_Encode(0xD800,text);text[n]=0;check(text,0xFFFD,3);
 n=Q_UTF8_Encode(0x110000,text);text[n]=0;check(text,0xFFFD,3);
 assert(Q_UTF8_Strlen("A\xD0\xAF\xF0\x9F\x98\x80")==3);
 // stepping back: whole sequences, but one byte at a time through codepage text
 assert(Q_UTF8_PrevCharStart("A\xD0\xAF",3)==1); assert(Q_UTF8_PrevCharStart("A\xF0\x9F\x98\x80",5)==1);
 assert(Q_UTF8_PrevCharStart("pi\xB3",3)==2); assert(Q_UTF8_PrevCharStart("\xB3\xB9",2)==1);
 assert(Q_UTF8_PrevCharStart("A",1)==0); assert(Q_UTF8_PrevCharStart("A",0)==0);
 assert(Q_UTF8_CharStart("A\xE4\xB8\xAD",3)==1); assert(Q_UTF8_CharStart("A\xE4\xB8\xAD",4)==4);
 assert(Q_UTF8_CharStart("pi\xB3",2)==2);
 assert(Q_UTF8_CharUnfinished("A\xE4\xB8",3)); assert(!Q_UTF8_CharUnfinished("A\xE4\xB8\xAD",4));
 assert(!Q_UTF8_CharUnfinished("pi\xB3",3)); assert(!Q_UTF8_CharUnfinished("",0));
 // telling UTF-8 text from codepage text
 assert(Q_UTF8_IsMultiByteText("a\xD0\x9F\xD1\x80 \xF0\x9F\x98\x80")); assert(!Q_UTF8_IsMultiByteText("plain")); assert(!Q_UTF8_IsMultiByteText(""));
 assert(!Q_UTF8_IsMultiByteText("d\xE9j\xE0")); assert(!Q_UTF8_IsMultiByteText("\xD0\x9F\xE9"));
 // codepage text that passes for UTF-8: E-acute + guillemet, sharp s + guillemet / squared, U-diaeresis + quote...
 {
  static const char *pairs[]={"\xC9\xBB","\xC9\xAB","\xC9\x85","\xDF\xAB","\xDF\xBB","\xDF\xB2","\xDF\x93","\xDC\xAB","\xDC\x93","\xC8\xBB","\xCD\xBB","\xD3\xBB","\xD9\xBB","\xDA\xBB","\xD6\xAB","\xD4\xAB"};
  // ...and letters that are not: Polish, Czech, Romanian, Azerbaijani, Vietnamese, Ewe, okina, raised h, Greek, Russian, Ukrainian, Kazakh, Armenian, Hebrew, Arabic, Pashto
  static const char *letters[]={"\xC2\xBB","\xC3\x89","\xC3\x9F","\xC5\x82","\xC5\xBB","\xC4\x85","\xC5\x99","\xC8\x99","\xC8\x9B","\xC9\x99","\xC6\xB0","\xC9\x94","\xCA\xBB","\xCA\xB0","\xCE\xBB","\xCF\x83","\xD0\xBB","\xD1\x85","\xD1\x94","\xD2\x91","\xD2\x9B","\xD2\xBB","\xD3\x99","\xD4\xBB","\xD5\xAB","\xD6\x85","\xD7\x91","\xD8\xB3","\xD9\x85","\xDA\xAB","A","","\xDF"};
  size_t i;
  for(i=0;i<sizeof(pairs)/sizeof(pairs[0]);i++) assert(Q_UTF8_IsCodepageText(pairs[i],1252)&&Q_UTF8_IsCodepageText(pairs[i],1250)&&Q_UTF8_IsCodepageText(pairs[i],0));
  for(i=0;i<sizeof(letters)/sizeof(letters[0]);i++) assert(!Q_UTF8_IsCodepageText(letters[i],0));
  assert(!Q_UTF8_IsCodepageText("\xC9\xBB",1251));
 }
 // letters that go together: Polish CZE,SC POL ROZA MEZCZYZNA meza, Czech MUZE dest, Russian EE, Ukrainian VID diyi...
 {
  static const char *polish[]={"\xCA\x8C","\xD3\xA3","\xD3\xAF","\xCA\xAF","\xEA\xBF\xB9","\xD9\x8E","\xE9\x9A\x9D"};
  static const char *russian[]={"\xC5\xA8","\xC2\xB2","\xC2\xB3","\xCF\xB3","\xE4\xB3\xBF","\xF1\xB3\xBA\xBF"};
  // ...and what must stay UTF-8: o acute, Russian ve and ghe, Arabic yeh, Vietnamese o grave, Korean, Chinese, emoji
  static const char *utf8[]={"\xC3\xB3","\xD0\xB2","\xD0\xB3","\xD9\x8A","\xC3\xB2","\xEA\xB0\x80","\xE4\xB8\xAD","\xF0\x9F\x98\x80","\xEA\xBF","\xE4"};
  size_t i;
  for(i=0;i<sizeof(polish)/sizeof(polish[0]);i++) assert(Q_UTF8_IsCodepageText(polish[i],1250)&&Q_UTF8_IsCodepageText(polish[i],0)&&!Q_UTF8_IsCodepageText(polish[i],1252));
  for(i=0;i<sizeof(russian)/sizeof(russian[0]);i++) assert(Q_UTF8_IsCodepageText(russian[i],1251)&&Q_UTF8_IsCodepageText(russian[i],0));
  for(i=0;i<sizeof(utf8)/sizeof(utf8[0]);i++) assert(!Q_UTF8_IsCodepageText(utf8[i],0));
 }
 puts("UTF-8 tests passed: all Unicode scalar values round-trip; invalid and truncated sequences preserve byte fallback.");
 return 0;
}
void QDECL Com_Printf(const char *fmt, ...) { (void)fmt; }
void QDECL Com_Error(int code, const char *fmt, ...) { (void)code; (void)fmt; abort(); }
