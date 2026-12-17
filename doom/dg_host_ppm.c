#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "doomgeneric.h"
#include "doomkeys.h"
static int frames;
void DG_Init(void){}
void DG_DrawFrame(void){
  frames++;
  if(frames==150||frames==400){
    char n[64]; snprintf(n,64,"frame%d.ppm",frames);
    FILE*f=fopen(n,"wb"); fprintf(f,"P6\n%d %d\n255\n",DOOMGENERIC_RESX,DOOMGENERIC_RESY);
    for(int i=0;i<DOOMGENERIC_RESX*DOOMGENERIC_RESY;i++){uint32_t p=DG_ScreenBuffer[i];fputc(p>>16,f);fputc(p>>8,f);fputc(p,f);}
    fclose(f);
  }
  if(frames>=420) exit(0);
}
void DG_SleepMs(uint32_t ms){}
uint32_t DG_GetTicksMs(void){ static uint32_t t; t+=29; return t; }   /* simulierte Zeit: ~35 Hz */
int DG_GetKey(int*pressed,unsigned char*key){
  static int n; n++;
  if(n==60){*pressed=1;*key=KEY_ENTER;return 1;} if(n==61){*pressed=0;*key=KEY_ENTER;return 1;}
  return 0;}
void DG_SetWindowTitle(const char*t){}
int main(int argc,char**argv){ doomgeneric_Create(argc,argv); for(;;) doomgeneric_Tick(); }
