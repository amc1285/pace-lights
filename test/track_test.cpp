// Track mode: firmware math, printed for comparison with the page (track_test.js).
#include <cstdio>
#include <cstring>
#include "../PaceLights/pace_logic.h"
int main(){
  Track K[6]; memset(K,0,sizeof(K));
  float taus[4]={0.9f,1.2f,1.5f,0};
  for(int c=0;c<4;c++){K[c].mode=TR_BLOCKS;K[c].bDist=25;K[c].bTime=3.9f;K[c].bTau=taus[c];K[c].bReact=c==1?0.15f:0;}
  K[4].mode=TR_FLY;K[4].fRunIn=20;K[4].fDelay=3;K[4].fDist=25;K[4].fTime=2.8f;
  K[5].mode=TR_FLY;K[5].fRunIn=30;K[5].fDelay=4.2f;K[5].fDist=20;K[5].fTime=2.35f;
  for(int c=0;c<6;c++) for(float t=-3;t<9;t+=0.037f){
    TrackState s=trackState(K[c],t);
    printf("%d %.3f %d %.4f %.3f\n",c,t,(int)s.phase,s.x,trackEnd(K[c]));
  }
}
