#include "Nexora/RHI/PoseSamplingABI.inc"
#include "Nexora/RHI/PoseBlendABI.inc"
StructuredBuffer<uint> input : register(t0);
RWStructuredBuffer<uint> output : register(u1);
RWStructuredBuffer<uint> secondary : register(u2);
RWStructuredBuffer<uint> config : register(u3);
struct Pose {float3 t;float4 q;float3 s;};
uint word(bool other,uint at){return other?secondary[at]:input[at];}
Pose readPose(bool other,uint joint,inout bool bad){
    uint at=NEXORA_POSE_OUTPUT_HEADER_WORDS+joint*NEXORA_POSE_OUTPUT_JOINT_WORDS;
    Pose p;
    p.t=float3(asfloat(word(other,at)),asfloat(word(other,at+1)),asfloat(word(other,at+2)));
    p.q=float4(asfloat(word(other,at+3)),asfloat(word(other,at+4)),asfloat(word(other,at+5)),asfloat(word(other,at+6)));
    p.s=float3(asfloat(word(other,at+7)),asfloat(word(other,at+8)),asfloat(word(other,at+9)));
    float norm=dot(p.q,p.q);
    bad=bad || !all(isfinite(p.t)) || !all(isfinite(p.q)) || !all(isfinite(p.s)) ||
        any(abs(p.t)>1e6) || any(p.s<1e-6) || any(p.s>1e6) || !isfinite(norm) || abs(sqrt(norm)-1)>0.001 ||
        word(other,at+10)!=0 || word(other,at+11)!=0;
    return p;
}
void refuse(uint at){for(uint c=0;c<10;++c)output[at+c]=0;output[at+10]=2;output[at+11]=0;}
[shader("compute")]
[numthreads(1,1,1)]
void computeMain(uint3 gid:SV_DispatchThreadID){
    uint joints=config[2];float factor=asfloat(config[5]);
    bool valid=config[0]==NEXORA_POSE_BLEND_MAGIC && config[1]==NEXORA_POSE_BLEND_ABI_VERSION &&
        joints>0 && joints<=NEXORA_POSE_MAX_JOINTS && config[3]==NEXORA_POSE_BLEND_INPUT_WORDS &&
        config[4]==NEXORA_POSE_OUTPUT_WORDS && isfinite(factor) && factor>=0 && factor<=1 && config[6]==0 && config[7]==0 &&
        input[0]==NEXORA_POSE_OUTPUT_MAGIC && input[1]==joints && input[2]==NEXORA_POSE_ABI_VERSION && input[3]==0 &&
        secondary[0]==NEXORA_POSE_OUTPUT_MAGIC && secondary[1]==joints && secondary[2]==NEXORA_POSE_ABI_VERSION && secondary[3]==0;
    if(gid.x==0){output[0]=NEXORA_POSE_OUTPUT_MAGIC;output[1]=valid?joints:0;output[2]=NEXORA_POSE_ABI_VERSION;output[3]=valid?0:1;}
    if(!valid || gid.x>=joints)return;
    uint at=NEXORA_POSE_OUTPUT_HEADER_WORDS+gid.x*NEXORA_POSE_OUTPUT_JOINT_WORDS;
    float mask=asfloat(config[NEXORA_POSE_BLEND_HEADER_WORDS+gid.x]);
    if(!isfinite(mask) || mask<0 || mask>1){refuse(at);return;}
    float t=mask*factor;bool bad=false;
    if(t==0 || t==1){
        // Endpoint selection preserves all ten authored GPU scalar bits and does not inspect
        // inactive per-joint data. Both global headers remain mandatory.
        readPose(t==1,gid.x,bad);
        if(bad){refuse(at);return;}
        for(uint c=0;c<10;++c)output[at+c]=word(t==1,at+c);
        output[at+10]=0;output[at+11]=0;return;
    }
    Pose a=readPose(false,gid.x,bad),b=readPose(true,gid.x,bad),p;
    if(bad){refuse(at);return;}
    float4 q=dot(a.q,b.q)<0?-b.q:b.q;
    p.t=a.t*(1-t)+b.t*t;p.s=a.s*(1-t)+b.s*t;p.q=a.q*(1-t)+q*t;
    float norm=dot(p.q,p.q);
    if(!isfinite(norm) || norm<=1e-20){refuse(at);return;}
    p.q/=sqrt(norm);
    if(!all(isfinite(p.t)) || !all(isfinite(p.s)) || !all(isfinite(p.q)) || any(abs(p.t)>1e6) || any(p.s<1e-6) || any(p.s>1e6)){refuse(at);return;}
    for(uint c=0;c<3;++c){output[at+c]=asuint(p.t[c]);output[at+7+c]=asuint(p.s[c]);}
    for(uint c=0;c<4;++c)output[at+3+c]=asuint(p.q[c]);
    output[at+10]=0;output[at+11]=0;
}
