#include <cstdio>
#include <cstring>
#include "../PaceLights/pace_logic.h"
int main(){
  Lane L[8]; memset(L,0,sizeof(L));
  // A: 10x100 @1:40 hold 1:10, 4 swimmers, 5s spacing; swimmer 3 override 1:15
  L[0].reps=10;L[0].dist=100;L[0].interval=100;L[0].hold=70;L[0].spacing=5;L[0].swimmers=4;L[0].overrides[2]=75;
  // B: 1x500 race splits for swimmer 1, others hold 5:30
  L[1].reps=1;L[1].dist=500;L[1].interval=480;L[1].hold=330;L[1].spacing=10;L[1].swimmers=2;L[1].nSplits[0]=20;
  float sp[20]={14.1,15.7,15.7,15.7,15.7,15.7,15.7,15.7,15.7,15.7,15.7,15.6,15.6,15.6,15.6,15.6,15.5,15.3,15.2,14.9};
  for(int j=0;j<20;j++)L[1].splits[0][j]=sp[j];
  // C: infinite 50s @1:00 hold :35, 3 swimmers, delay 3
  L[2].reps=-1;L[2].dist=50;L[2].interval=60;L[2].hold=35;L[2].spacing=10;L[2].delay=3;L[2].swimmers=3;
  // D: broken 200 IM, 4x50 @1:00 holds 29/31/35/30, 3 swimmers 10s apart; swimmer 2 override is ignored
  L[3].reps=4;L[3].dist=50;L[3].interval=60;L[3].hold=40;L[3].spacing=10;L[3].swimmers=3;L[3].overrides[1]=45;
  L[3].nRepHolds=4;L[3].repHolds[0]=29;L[3].repHolds[1]=31;L[3].repHolds[2]=35;L[3].repHolds[3]=30;
  // E: underwaters, 10x25 @:30, 15 yd at 2.5 yd/s, 4 swimmers 5s apart
  L[1].mode=MODE_RACE; L[3].mode=MODE_REPEAT; L[4].mode=MODE_UW;
  // F: same as D but Pace picked: repeat times kept but not used, swimmer 2 holds 45
  L[5]=L[3]; L[5].mode=MODE_PACE;
  // G: same as B but Pace picked: splits kept but not used
  L[6]=L[1]; L[6].mode=MODE_PACE;
  // H: same as D, swimmers 1 and 3 have their own broken IM times, swimmer 2 uses the lane list
  L[7]=L[3]; L[7].nSwRep[0]=4; L[7].nSwRep[2]=4;
  {float a[4]={28,30,34,29},b[4]={32,34,38,33}; for(int j=0;j<4;j++){L[7].swRep[0][j]=a[j];L[7].swRep[2][j]=b[j];}}
  L[4].reps=10;L[4].dist=25;L[4].interval=30;L[4].hold=20;L[4].spacing=5;L[4].swimmers=4;L[4].uwYd=15;L[4].uwSpeed=2.5f;L[4].overrides[1]=18;
  for(int c=0;c<8;c++) for(int k=0;k<L[c].swimmers;k++) for(float t=-5;t<700;t+=3.7f){
    SwimState s=swimmerState(L[c],k,t);
    printf("%d %d %.1f %d %.3f %.3f %.3f\n",c,k,t,(int)s.phase,s.phase==SWIM?s.x:0.f,s.wait,s.end);
  }
}
