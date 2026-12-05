#include "Nexora/RHI/PoseSamplingABI.inc"
StructuredBuffer<uint> input : register(t0);
RWStructuredBuffer<uint> output : register(u1);
uint halfword(uint base, uint component) {
    return (input[base+component/2] >> ((component%2)*16)) & 65535;
}
float signedUnit(uint value) {
    int signedValue=value<32768 ? int(value) : int(value)-65536;
    return float(signedValue)/32767.0;
}
float4 canonical(float4 q) {
    q=q/sqrt(dot(q,q));
    float sign=q.w!=0 ? q.w : q.z!=0 ? q.z : q.y!=0 ? q.y : q.x;
    return sign<0 ? -q : q;
}
float4 shortestSlerp(float4 a, float4 b, float t) {
    float cosine=dot(a,b);
    if(cosine<0) { b=-b;cosine=-cosine; }
    if(cosine>0.9995) {
        float4 q=a+(b-a)*t;
        return q/sqrt(dot(q,q));
    }
    float theta=acos(clamp(cosine,-1.0,1.0)), divisor=sin(theta);
    return a*(sin((1-t)*theta)/divisor)+b*(sin(t*theta)/divisor);
}
[shader("compute")]
[numthreads(1,1,1)]
void computeMain(uint3 gid : SV_DispatchThreadID) {
    uint joints=input[2];float t=asfloat(input[5]);
    bool valid=input[0]==NEXORA_POSE_INPUT_MAGIC && input[1]==NEXORA_POSE_ABI_VERSION &&
        joints>0 && joints<=NEXORA_POSE_MAX_JOINTS && input[3]==NEXORA_POSE_INPUT_WORDS &&
        input[4]==NEXORA_POSE_OUTPUT_WORDS && isfinite(t) && t>=0 && t<=1 && input[6]==0 && input[7]==0;
    if(gid.x==0) {
        output[0]=NEXORA_POSE_OUTPUT_MAGIC;output[1]=valid?joints:0;
        output[2]=NEXORA_POSE_ABI_VERSION;output[3]=valid?0:1;
    }
    if(!valid || gid.x>=joints) return;
    uint base=NEXORA_POSE_HEADER_WORDS+gid.x*NEXORA_POSE_JOINT_WORDS;
    float values[2][6];float4 rotations[2];bool bad=false;
    for(uint side=0;side<2;++side) {
        uint samples=base+12+side*5;
        for(uint channel=0;channel<6;++channel) {
            float low=asfloat(input[base+channel]), high=asfloat(input[base+6+channel]);
            bad=bad || !isfinite(low) || !isfinite(high) || abs(low)>1e6 || abs(high)>1e6 ||
                low>high || (channel>=3 && low<1e-6);
            uint index=channel<3?channel:channel+4;
            // Convex sum avoids overflow and retains equal/static channels exactly.
            float u=float(halfword(samples,index))/65535.0;
            values[side][channel]=low==high?low:low*(1-u)+high*u;
        }
        float4 q=float4(signedUnit(halfword(samples,3)),signedUnit(halfword(samples,4)),
                        signedUnit(halfword(samples,5)),signedUnit(halfword(samples,6)));
        float squared=dot(q,q);
        bad=bad || !isfinite(squared) || abs(sqrt(squared)-1)>0.0001;
        // Never normalize a malformed zero quaternion.
        rotations[side]=squared>0 ? canonical(q) : float4(0,0,0,1);
    }
    float4 rotation=shortestSlerp(rotations[0],rotations[1],t);
    float result[10];
    for(uint c=0;c<3;++c) {
        result[c]=values[0][c]==values[1][c]?values[0][c]:values[0][c]*(1-t)+values[1][c]*t;
        result[7+c]=values[0][3+c]==values[1][3+c]?values[0][3+c]:values[0][3+c]*(1-t)+values[1][3+c]*t;
    }
    for(uint c=0;c<4;++c) result[3+c]=rotation[c];
    for(uint c=0;c<10;++c) bad=bad || !isfinite(result[c]);
    uint at=NEXORA_POSE_OUTPUT_HEADER_WORDS+gid.x*NEXORA_POSE_OUTPUT_JOINT_WORDS;
    for(uint c=0;c<10;++c) output[at+c]=asuint(bad?0.0:result[c]);
    output[at+10]=bad?2:0;output[at+11]=0;
}
