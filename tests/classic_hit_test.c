/* SPDX-License-Identifier: GPL-3.0-only */
#include <assert.h>
#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include "classic_hit.h"
static classic_setup_t scratch;
static double test(int model,int kind)
{
    classic_hit_t a,b,c;float x[32],y[32],z[32];double energy=0,other=0;
    if(model==8){classic8_start(&a.eight,&scratch,kind,100,123,0,0);classic8_start(&b.eight,&scratch,kind,100,123,0,0);classic8_start(&c.eight,&scratch,kind,70,456,0,0);}
    else{classic9_start(&a.nine,&scratch,kind,100,123,0,0);classic9_start(&b.nine,&scratch,kind,100,123,0,0);classic9_start(&c.nine,&scratch,kind,70,456,0,0);}
    for(int i=0;i<1400;i++){
        if(model==8){classic8_render(&a.eight,x,32);classic8_render(&c.eight,z,32);classic8_render(&b.eight,y,32);}
        else{classic9_render(&a.nine,x,32);classic9_render(&c.nine,z,32);classic9_render(&b.nine,y,32);}
        assert(!memcmp(x,y,sizeof x));
        for(int j=0;j<32;++j){assert(isfinite(x[j])&&isfinite(z[j]));energy+=(double)x[j]*x[j];other+=(double)z[j]*z[j];}
    }
    assert(energy>1e-8&&other>1e-8);
    printf("%d sound %02d energy %.7g independent %.7g\n",model,kind,energy,other);return energy;
}
static void start_edit(classic_hit_t *h,int model,int kind,const uint8_t *p){
    if(model==8)classic8_start_edit(&h->eight,&scratch,kind,100,123,p);
    else classic9_start_edit(&h->nine,&scratch,kind,100,123,p);
}
static void render_edit(classic_hit_t *h,int model,float *out){
    if(model==8)classic8_render(&h->eight,out,32);else classic9_render(&h->nine,out,32);
}
static void edit_tests(void){
    const uint8_t neutral[CE_COUNT]=CLASSIC_EDIT_DEFAULTS;
    double weakest=1e9;int count=0;
    for(int model=8;model<=9;model++)for(int kind=0;kind<16;kind++){
        classic_hit_t a,b;float x[32],y[32];
        start_edit(&a,model,kind,neutral);
        if(model==8)classic8_start(&b.eight,&scratch,kind,100,123,0,0);
        else classic9_start(&b.nine,&scratch,kind,100,123,0,0);
        for(int n=0;n<1400;n++){render_edit(&a,model,x);render_edit(&b,model,y);assert(!memcmp(x,y,sizeof x));}
        for(int p=0;p<CE_COUNT;p++){
            uint8_t lo[CE_COUNT],hi[CE_COUNT];memcpy(lo,neutral,CE_COUNT);memcpy(hi,neutral,CE_COUNT);
            lo[p]=0;hi[p]=127;
            start_edit(&a,model,kind,lo);start_edit(&b,model,kind,hi);
            double err=0,energy=0,ea=0,eb=0;
            for(int n=0;n<1400;n++){
                render_edit(&a,model,x);render_edit(&b,model,y);
                for(int j=0;j<32;j++){
                    assert(isfinite(x[j])&&isfinite(y[j])&&fabsf(x[j])<128.0f&&fabsf(y[j])<128.0f);
                    double d=x[j]-y[j];err+=d*d;ea+=(double)x[j]*x[j];eb+=(double)y[j]*y[j];
                }
            }
            energy=ea+eb;double diff=err/(energy+1e-20);
            if(diff<weakest)weakest=diff;
            if(!(diff>0.0001&&ea>1e-9&&eb>1e-9))fprintf(stderr,"EDIT ineffective/silent: model=%d kind=%d param=%d diff=%g ea=%g eb=%g\n",model,kind,p,diff,ea,eb);
            assert(diff>0.0001&&ea>1e-9&&eb>1e-9);count++;
        }
    }
    printf("PASS: %d sound/control pairs; neutral bit-exact; weakest normalized difference %.6g\n",count,weakest);
}
/* A nonzero envelope alone is not a useful duration test: check actual
 * audio after 0.5/1/2 seconds, monotonic overall tail and exact end. */
static void cymbal_tests(void){
    const int kinds[]={C9_CRASH,C9_RIDE,C9_SPLASH};
    const int duration[]={3000,3800,1100};
    for(int k=0;k<3;k++){
        double rms[3][6]={0};unsigned counts[3][6]={0};unsigned last[3]={0};
        for(int j=0;j<3;j++){
            uint8_t p[CE_COUNT]=CLASSIC_EDIT_DEFAULTS;p[CE_DECAY]=j==0?0:j==1?64:127;
            classic_hit_t h;start_edit(&h,9,kinds[k],p);float x[32];
            for(unsigned n=0;n<44100u*7/32;n++){
                int live=classic9_render(&h.nine,x,32);
                for(unsigned i=0;i<32;i++){
                    unsigned frame=n*32+i,win=frame/22050u;
                    if(win<6){rms[j][win]+=(double)x[i]*x[i];counts[j][win]++;}
                    assert(isfinite(x[i]));
                }
                if(live)last[j]=n*32;
            }
        }
        for(int j=0;j<3;j++)for(int i=0;i<6;i++)rms[j][i]=sqrt(rms[j][i]/counts[j][i]);
        printf("CYMBAL %d duration-ms %u/%u/%u RMS half-sec %.6g %.6g %.6g %.6g %.6g %.6g\n",kinds[k],last[0]*1000/44100,last[1]*1000/44100,last[2]*1000/44100,rms[1][0],rms[1][1],rms[1][2],rms[1][3],rms[1][4],rms[1][5]);
        assert(last[0]<last[1]&&last[1]<last[2]);
        assert(abs((int)(last[1]*1000/44100)-duration[k])<5);
        assert(rms[1][1]>rms[1][0]*0.025);
        if(k<2){assert(rms[1][2]>rms[1][0]*0.012);assert(rms[2][4]>rms[2][0]*0.008);}
        assert(rms[1][0]>rms[1][1]);
    }
    puts("PASS: extended crash, ride, splash audible tails and independent DECAY");
}
int main(void){
    printf("COMPACT_STATE_BYTES 808=%zu 909=%zu union=%zu setup=%zu\n",sizeof(classic8_hit_t),sizeof(classic9_hit_t),sizeof(classic_hit_t),sizeof(classic_setup_t));
    for(int i=0;i<C8_COUNT;i++)test(8,i);
    double e[C9_COUNT];for(int i=0;i<C9_COUNT;i++)e[i]=test(9,i);
    const int base[]={C9_KICK,C9_SNARE,C9_CH,C9_RIDE,C9_CRASH};
    for(int i=0;i<5;i++)assert(fabs(e[C9_KICK2+i]-e[base[i]])>1e-5);
    // Sounding state is copied by the existing fade-tail retirement operation.
    classic_hit_t a,b;float x[32],y[32];classic9_start(&a.nine,&scratch,C9_RIDE,120,42,0,0);
    for(int i=0;i<12;i++)classic9_render(&a.nine,x,32);
    b=a;
    for(int i=0;i<100;i++){classic9_render(&a.nine,x,32);classic9_render(&b.nine,y,32);assert(!memcmp(x,y,sizeof x));}
    classic8_start(&a.eight,&scratch,C8_CYM,120,42,0,0);
    for(int i=0;i<12;i++)classic8_render(&a.eight,x,32);
    b=a;
    for(int i=0;i<100;i++){classic8_render(&a.eight,x,32);classic8_render(&b.eight,y,32);assert(!memcmp(x,y,sizeof x));}
    puts("PASS: 32 independent hit voicings, deterministic interleaving, distinct 909 variants and copyable fade tails");
    edit_tests();
    cymbal_tests();
}
