#include "Nexora/RHI/PoseSamplingABI.inc"
#include "Nexora/RHI/PoseBlendABI.inc"
#include "Nexora/RHI/PoseAdditiveABI.inc"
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
float4 multiply(float4 a,float4 b){
    return float4(a.w*b.xyz+b.w*a.xyz+cross(a.xyz,b.xyz),a.w*b.w-dot(a.xyz,b.xyz));
}
float4 canonical(float4 q){
    bool flip=q.w!=0?q.w<0:q.z!=0?q.z<0:q.y!=0?q.y<0:q.x<0;
    return flip?-q:q;
}
void additive(uint joint,float weight,uint at){
    bool bad=false;Pose base=readPose(false,joint,bad);
    if(bad){refuse(at);return;}
    // Zero weight preserves the base bits and does not inspect inactive reference/overlay joints.
    if(weight==0){for(uint c=0;c<10;++c)output[at+c]=input[at+c];output[at+10]=0;output[at+11]=0;return;}
    Pose overlay=readPose(true,joint,bad),reference,p;
    uint referenceAt=NEXORA_POSE_ADDITIVE_HEADER_WORDS+joint*NEXORA_POSE_ADDITIVE_JOINT_WORDS+1;
    reference.t=float3(asfloat(config[referenceAt]),asfloat(config[referenceAt+1]),asfloat(config[referenceAt+2]));
    reference.q=float4(asfloat(config[referenceAt+3]),asfloat(config[referenceAt+4]),asfloat(config[referenceAt+5]),asfloat(config[referenceAt+6]));
    reference.s=float3(asfloat(config[referenceAt+7]),asfloat(config[referenceAt+8]),asfloat(config[referenceAt+9]));
    float norm=dot(reference.q,reference.q);
    bad=bad || !all(isfinite(reference.t)) || any(abs(reference.t)>1e6) ||
        !all(isfinite(reference.q)) || !isfinite(norm) || abs(sqrt(norm)-1)>0.001 ||
        !all(isfinite(reference.s)) || any(reference.s<1e-6) || any(reference.s>1e6);
    if(bad){refuse(at);return;}
    reference.q/=sqrt(norm);overlay.q=normalize(overlay.q);base.q=normalize(base.q);
    float4 delta=canonical(normalize(multiply(overlay.q,float4(-reference.q.xyz,reference.q.w))));
    float magnitude=length(delta.xyz);
    float angle=atan2(magnitude,delta.w)*weight;
    float4 power=magnitude>1e-20?float4(delta.xyz*(sin(angle)/magnitude),cos(angle)):float4(0,0,0,1);
    p.q=canonical(normalize(multiply(power,base.q)));
    p.t=base.t+weight*(overlay.t-reference.t);
    p.s=exp(log(base.s)+weight*(log(overlay.s)-log(reference.s)));
    if(!all(isfinite(p.t)) || !all(isfinite(p.s)) || !all(isfinite(p.q)) || any(abs(p.t)>1e6) || any(p.s<1e-6) || any(p.s>1e6)){refuse(at);return;}
    for(uint c=0;c<3;++c){output[at+c]=asuint(p.t[c]);output[at+7+c]=asuint(p.s[c]);}
    for(uint c=0;c<4;++c)output[at+3+c]=asuint(p.q[c]);
    output[at+10]=0;output[at+11]=0;
}
[shader("compute")]
[numthreads(1,1,1)]
void computeMain(uint3 gid:SV_DispatchThreadID){
    uint configWords,configStride;config.GetDimensions(configWords,configStride);
    uint joints=config[2];float factor=asfloat(config[5]);
    bool isAdditive=config[0]==NEXORA_POSE_ADDITIVE_MAGIC;
    bool layout=isAdditive?
        config[1]==NEXORA_POSE_ADDITIVE_ABI_VERSION && config[3]==NEXORA_POSE_ADDITIVE_INPUT_WORDS && configWords>=NEXORA_POSE_ADDITIVE_INPUT_WORDS:
        config[0]==NEXORA_POSE_BLEND_MAGIC && config[1]==NEXORA_POSE_BLEND_ABI_VERSION && config[3]==NEXORA_POSE_BLEND_INPUT_WORDS;
    bool valid=layout && configStride==4 &&
        joints>0 && joints<=NEXORA_POSE_MAX_JOINTS &&
        config[4]==NEXORA_POSE_OUTPUT_WORDS && isfinite(factor) && factor>=0 && factor<=1 && config[6]==0 && config[7]==0 &&
        input[0]==NEXORA_POSE_OUTPUT_MAGIC && input[1]==joints && input[2]==NEXORA_POSE_ABI_VERSION && input[3]==0 &&
        secondary[0]==NEXORA_POSE_OUTPUT_MAGIC && secondary[1]==joints && secondary[2]==NEXORA_POSE_ABI_VERSION && secondary[3]==0;
    if(gid.x==0){output[0]=NEXORA_POSE_OUTPUT_MAGIC;output[1]=valid?joints:0;output[2]=NEXORA_POSE_ABI_VERSION;output[3]=valid?0:1;}
    if(!valid || gid.x>=joints)return;
    uint at=NEXORA_POSE_OUTPUT_HEADER_WORDS+gid.x*NEXORA_POSE_OUTPUT_JOINT_WORDS;
    float mask=asfloat(config[isAdditive?NEXORA_POSE_ADDITIVE_HEADER_WORDS+gid.x*NEXORA_POSE_ADDITIVE_JOINT_WORDS:NEXORA_POSE_BLEND_HEADER_WORDS+gid.x]);
    if(!isfinite(mask) || mask<0 || mask>1){refuse(at);return;}
    float t=mask*factor;
    if(isAdditive){additive(gid.x,t,at);return;}
    bool bad=false;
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
