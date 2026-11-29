#include "motion.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
int main(void)
{
    const unsigned f[]={50,100,250,400};printf("{\"drive_g_peak\":0.5,\"filtered_peak_g\":{");
    for(unsigned j=0;j<4;j++){
        motion_t state={0};motion_output_t m;double peak=0;
        for(unsigned i=0;i<5000;i++){
            double t=i*0.0012;
            int16_t x=lround(sin(2*3.141592653589793*t*f[j]+0.47)*.5/.000976);
            int16_t input[]={0,0,0,x,0,1025};
            if(motion_sample(&state,(uint64_t)i*1200,input,false,&(speed_aid_t){0},&m) && t>1)
                peak=fmax(peak,fabs(m.axes[3]*.000976));
        }
        assert(peak<.13);
        printf("%s\"%u\":%.5f",j?",":"",f[j],peak);
    }
    puts("}}");
}
