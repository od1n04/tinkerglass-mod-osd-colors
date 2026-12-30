#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include "tg.h"
typedef struct{int x1,y1,x2,y2;}R; typedef struct{int x,y;}P; typedef struct{unsigned char r,g,b,a;}K;
extern long DuFontOSDFontSize32[],Other[],__vmt_ViewsText[]; extern K fb[40][400];
void*EwLoadResource(const void*,const void*);void*EwNewObjectIndirect(const void*,int);void ViewsText_OnSetFont(void*,void*);void ViewsText_Draw(void*,void*,R,P,int,int);
void tg_mod_changed(int);
static char color[32]="Rainbow";
static void lg(char l,const char*c,const char*f,...){va_list a;va_start(a,f);printf("  [%c] ",l);vprintf(f,a);puts("");va_end(a);}
static int cfg(const char*m,const char*k,char*o,int n){return snprintf(o,n,"%s",!strcmp(k,"color")?color:"24");}
static int uniq(void){int n=0;for(int x=4;x<203;x++)n+=!!memcmp(&fb[5][x],&fb[5][x-1],4);return n+1;}
int main(void){
 tg_host h={0};h.mod_id="osd_colors";h.log=lg;h.cfg_get=cfg;
 assert(!tg_mod_init(&h));
 void*o=EwLoadResource(Other,0),*f=EwLoadResource(DuFontOSDFontSize32,0);
 int expect=getenv("OFF")?1:9; R c={3,2,203,30};P p={0,0};
 char*t=EwNewObjectIndirect(__vmt_ViewsText,0);ViewsText_OnSetFont(t,f);char cp[0x280];memcpy(cp,t,0x280);
#define DRAW memset(fb,0,sizeof(K)*40*400);ViewsText_Draw(t,0,c,p,255,1)
 DRAW;printf("white OSD text: %d colour strips\n",uniq());assert(uniq()==expect);assert(!memcmp(cp,t,0x280));
 for(int y=2;y<30;y++)for(int x=3;x<203;x++)assert(fb[y][x].a==255);
 K full[400];memcpy(full,fb[5],sizeof full);
 memset(fb,0,sizeof(K)*40*400);R q={90,2,131,30};ViewsText_Draw(t,0,q,p,255,1);for(int x=90;x<131;x++)assert(!memcmp(&fb[5][x],&full[x],4));puts("partial redraw matches");
 if(expect>1){strcpy(color,"Pink");tg_mod_changed(1);DRAW;assert(uniq()==1&&fb[5][9].g==0x4f);strcpy(color,"Off");tg_mod_changed(1);DRAW;assert(fb[5][9].g==255);strcpy(color,"Neon");tg_mod_changed(1);puts("live switch works");}
 ViewsText_OnSetFont(t,o);DRAW;assert(uniq()==1&&fb[5][9].g==255);puts("other font untouched");
 ViewsText_OnSetFont(t,f);K red={255,40,40,255};for(int i=0;i<0x280-4;i+=4)if(!memcmp(t+i,"\xff\xff\xff\xff",4))memcpy(t+i,&red,4);
 DRAW;assert(uniq()==1&&!memcmp(&fb[5][9],&red,4));puts("red warning untouched");puts("OK");}
