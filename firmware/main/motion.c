#include "motion.h"
#include <math.h>
#include <string.h>

static const float g0=9.80665f,rad=0.01745329252f;
static float norm(const float v[3]){return sqrtf(v[0]*v[0]+v[1]*v[1]+v[2]*v[2]);}
static void normalize(float v[3]){float n=norm(v);if(n>0)for(int i=0;i<3;i++)v[i]/=n;}

bool motion_sample(motion_t *s,uint64_t us,const int16_t v[6],bool wheels_still,
                   const speed_aid_t *aid,motion_output_t *out)
{
    bool gap=s->had_sample && (us<=s->last || us-s->last>20000);
    if(gap){memset(s,0,sizeof(*s));s->interval_flags=MOTION_GAP;}
    float dt=s->had_sample?(us-s->last)*1e-6f:0;
    float alpha=dt/(dt+0.00568f); // two 28 Hz poles ahead of the 100 Hz output
    bool clip=false, gyro_clip=false;
    for(int i=0;i<6;i++){
        if(v[i]>=32760 || v[i]<=-32760){clip=true;if(i<3)gyro_clip=true;}
        if(!s->had_sample)s->low[i]=s->filtered[i]=v[i];
        s->low[i]+=alpha*(v[i]-s->low[i]);
        s->filtered[i]+=alpha*(s->low[i]-s->filtered[i]);
    }
    if(!s->had_sample)s->next_output=us;
    s->last=us;s->had_sample=true;
    if(clip)s->interval_flags|=MOTION_CLIPPED;
    if(gyro_clip)s->aligned=false;
    float accel[3],omega[3];
    for(int i=0;i<3;i++){
        accel[i]=s->filtered[i+3]*0.000976f;
        omega[i]=s->filtered[i]*0.07f;
    }
    bool speed_ok=aid->valid && us>=aid->stamp && us-aid->stamp<=200000;
    bool still=wheels_still && (!speed_ok || aid->speed<0.5f) &&
               fabsf(norm(accel)-1)<0.06f && norm(omega)<2.5f && !clip;
    if(!s->aligned){
        if(!still){
            s->calibration_samples=0;
            memset(s->bias_sum,0,sizeof(s->bias_sum));memset(s->grav_sum,0,sizeof(s->grav_sum));
        } else {
            if(!s->calibration_samples)s->align_start=us;
            ++s->calibration_samples;
            for(int i=0;i<3;i++){s->bias_sum[i]+=omega[i];s->grav_sum[i]+=accel[i];}
            if(us-s->align_start>=1000000 && s->calibration_samples>=500){
                for(int i=0;i<3;i++){
                    s->bias[i]=s->bias_sum[i]/s->calibration_samples;
                    s->up[i]=s->grav_sum[i]/s->calibration_samples;
                }
                normalize(s->up);s->aligned=true;s->reacquiring=false;s->aid_at=us;
            }
        }
    }
    bool corrected=false;
    if(s->aligned){
        if(us-s->aid_at>3000000){s->reacquiring=true;s->agreement_since=0;}
        for(int i=0;i<3;i++)omega[i]=(omega[i]-s->bias[i])*rad;
        float *u=s->up;
        float derivative[3]={u[1]*omega[2]-u[2]*omega[1],u[2]*omega[0]-u[0]*omega[2],u[0]*omega[1]-u[1]*omega[0]};
        for(int i=0;i<3;i++)u[i]+=dt*derivative[i];
        normalize(u);
        // Forward body velocity v shortens the gravity estimate by dv/dt and omega x v.
        // This retains the earth vertical during a coordinated turn on a level track.
        if(!still && speed_ok){
            accel[0]-=aid->longitudinal/g0;
            accel[1]-=aid->speed*omega[2]/g0;
            accel[2]+=aid->speed*omega[1]/g0;
        }
        float n=norm(accel);
        if(!clip && (still || speed_ok) && fabsf(n-1)<0.18f){
            float gain=dt/(dt+0.8f);
            for(int i=0;i<3;i++)u[i]+=gain*(accel[i]/n-u[i]);
            normalize(u);corrected=true;s->aid_at=us;
            if(s->reacquiring){
                float dot=(u[0]*accel[0]+u[1]*accel[1]+u[2]*accel[2])/n;
                if(dot<0.99939f)s->agreement_since=0; // about 2 degrees
                else if(!s->agreement_since)s->agreement_since=us;
                else if(us-s->agreement_since>=400000)s->reacquiring=false;
            }
        }
    }
    if(s->reacquiring && !corrected)s->agreement_since=0;
    if(us<s->next_output)return false;
    s->next_output+=((us-s->next_output)/10000+1)*10000;
    out->flags=s->interval_flags | (s->aligned?MOTION_ALIGNED:0) | (corrected?MOTION_AIDED:0);
    s->interval_flags=0;
    for(int i=0;i<6;i++){
        float counts=s->filtered[i];
        if(i<3 && s->aligned)counts-=s->bias[i]/0.07f;
        out->axes[i]=(int16_t)lroundf(fmaxf(-32768,fminf(32767,counts)));
    }
    for(int i=0;i<3;i++){
        if(fabsf(out->axes[i]*0.07f)>163.835f || fabsf(out->axes[i+3]*0.000976f)>4.17457f)
            out->flags|=MOTION_WIRE_LIMIT;
    }
    out->roll=out->pitch=INT16_MIN;
    if(s->aligned && !s->reacquiring && us-s->aid_at<=3000000 && !(out->flags&MOTION_CLIPPED)){
        out->flags|=MOTION_VALID;
        out->roll=lroundf(atan2f(s->up[1],s->up[2])*100/rad);       // right lean positive
        out->pitch=lroundf(atan2f(s->up[0],hypotf(s->up[1],s->up[2]))*100/rad); // nose up positive
    }
    return true;
}
