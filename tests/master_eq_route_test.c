/* Production master EQ routing and SYNTH bar geometry regression. */
#define main hostsim_main
#include "hostsim.c"
#undef main
#include "../firmware/src/eq_vertical_ui.h"
static int bad;
#define CHECK(x) do{if(!(x)){printf("FAIL %d: %s\n",__LINE__,#x);bad++;}}while(0)
int main(void)
{
    int32_t left[CTL],right[CTL],expected_l[CTL],expected_r[CTL];
    int32_t c[CTL],d[CTL],r[CTL],sl[CTL],sr[CTL];
    eq_dsp_t expected;
    host_tracks_init();
    eq_dsp_init(&global_eq_state);eq_dsp_init(&expected);
    global_eq_on=1;global_eq_gain[0]=-10;global_eq_gain[1]=5;global_eq_gain[2]=5;
    const int8_t gains[3]={-10,5,5};
    int changed=0;
    for(uint32_t b=0;b<80;b++){
        for(uint32_t i=0;i<CTL;i++){
            c[i]=send_c[i]=100+i;d[i]=send_d[i]=-50-(int32_t)i;
            r[i]=send_r[i]=300+i;sl[i]=sl_l[i]=10+i;sr[i]=sl_r[i]=20+i;
            left[i]=mix_l[i]=osc_sine((b*CTL+i)*0x07123456u)>>2;
            right[i]=mix_r[i]=osc_sine((b*CTL+i)*0x05123456u)>>3;
        }
        memcpy(expected_l,left,sizeof left);memcpy(expected_r,right,sizeof right);
        eq_dsp_tick(&expected,gains,1);
        eq_dsp_process(&expected,0,expected_l,CTL);
        eq_dsp_process(&expected,1,expected_r,CTL);
        global_eq_block(CTL);
        CHECK(!memcmp(mix_l,expected_l,sizeof left) && !memcmp(mix_r,expected_r,sizeof right));
        CHECK(!memcmp(send_c,c,sizeof c)&&!memcmp(send_d,d,sizeof d)&&!memcmp(send_r,r,sizeof r));
        CHECK(!memcmp(sl_l,sl,sizeof sl)&&!memcmp(sl_r,sr,sizeof sr));
        changed|=memcmp(mix_l,left,sizeof left)!=0;
    }
    CHECK(changed && global_eq_tail);
    for(uint32_t b=0;b<20;b++){
        global_eq_on=0;
        memcpy(mix_l,left,sizeof left);memcpy(mix_r,right,sizeof right);
        global_eq_block(CTL);
    }
    CHECK(!memcmp(mix_l,left,sizeof left)&&!memcmp(mix_r,right,sizeof right));
    CHECK(!global_eq_tail);
    /* Check geometry imported from SYNTH: gain zero, both endpoints, full
     * column bounds and footer clearance. */
    ms_bar_geometry zero=ms_bar_geometry_of(MS_BAR_BIPOLAR,500);
    ms_bar_geometry pos=ms_bar_geometry_of(MS_BAR_BIPOLAR,1000);
    ms_bar_geometry neg=ms_bar_geometry_of(MS_BAR_BIPOLAR,0);
    CHECK(zero.height==0 && pos.y==MS_BAR_TOP+2 && neg.y==MS_BAR_TOP+MS_BAR_LEN/2+1);
    CHECK(pos.height>0 && neg.height>0 && neg.y+neg.height==MS_BAR_TOP+MS_BAR_LEN-2);
    CHECK(MS_BAR_X(3)+MS_BAR_W<=240 && MS_BAR_Y+MS_BAR_H<=222);
    printf("MASTER EQ route and vertical geometry: %d failures\n",bad);return !!bad;
}
