/* a stand-in for DJI's UI library */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
typedef struct{int x1,y1,x2,y2;}R; typedef struct{int x,y;}P; typedef struct{unsigned char r,g,b,a;}K;
typedef struct{void*vmt;char pad[0x60];void*str;void*font;int al;K c[4];char tail[0x200];}T;
long DuFontOSDFontSize22[3],DuFontOSDFontSize26[3],DuFontOSDFontSize32[3],DuFontOSDFontSize38[3],Other[3];
long __vmt_ViewsText[4];
K fb[40][400];
void*EwLoadResource(const void*r,const void*v){return (char*)calloc(1,64);}
void*EwNewObjectIndirect(const void*v,int d){T*t=calloc(1,sizeof*t);t->vmt=(void*)v;memset(t->c,255,16);return t;}
#ifndef NOCOL
void ViewsText_OnSetColor(T*t,K c){for(int i=0;i<4;i++)t->c[i]=c;}
#endif
#ifndef NOSTR
const void*EwNewStringAnsi(const char*s,int n){
    if(!s)return 0;
    size_t len=n<0?strlen(s):(size_t)n;
    uint16_t*u=calloc(len+1,sizeof(uint16_t));
    for(size_t i=0;i<len;i++)u[i]=(unsigned char)s[i];
    return u;
}
void ViewsText_OnSetString(T*t,const void*s){t->str=(void*)s;}
#endif
void ViewsText_OnSetFont(T*t,void*f){t->font=f;}
void ViewsText_Draw(T*t,void*cv,R c,P at,int o,int b){for(int y=c.y1;y<c.y2;y++)for(int x=c.x1;x<c.x2;x++){if(fb[y][x].a)abort();fb[y][x]=t->c[0];}}
int CoreRoot__DoesNeedUpdate(void*r){return 1;}
int invalidated;void*inv_root;R inv;void CoreGroup__InvalidateArea(void*r,R a){invalidated++;inv_root=r;inv=a;}
