#include "Nexora/RHI/SkinningABI.inc"
StructuredBuffer<uint> input : register(t0);
RWStructuredBuffer<uint> output : register(u1);
float4 row(uint offset) {
    return float4(asfloat(input[offset]), asfloat(input[offset+1]),
                  asfloat(input[offset+2]), asfloat(input[offset+3]));
}
void store(uint vertex, float3 position, float3 normal, uint flags) {
    uint at = NEXORA_SKIN_OUTPUT_HEADER_WORDS + vertex * NEXORA_SKIN_OUTPUT_VERTEX_WORDS;
    for(uint c=0;c<3;++c) {
        output[at+c]=asuint(position[c]);
        output[at+3+c]=asuint(normal[c]);
    }
    output[at+6]=flags;
    output[at+7]=0;
}
[shader("compute")]
[numthreads(1,1,1)]
void computeMain(uint3 gid : SV_DispatchThreadID) {
    uint vertices=input[2], joints=input[3];
    bool valid=input[0]==NEXORA_SKIN_INPUT_MAGIC && input[1]==NEXORA_SKIN_ABI_VERSION &&
        vertices>0 && vertices<=NEXORA_SKIN_MAX_VERTICES && joints>0 && joints<=NEXORA_SKIN_MAX_JOINTS &&
        input[4]==NEXORA_SKIN_INPUT_WORDS && input[5]==NEXORA_SKIN_OUTPUT_WORDS && input[6]==0 && input[7]==0;
    if(gid.x==0) {
        output[0]=NEXORA_SKIN_OUTPUT_MAGIC;
        output[1]=valid ? vertices : 0;
        output[2]=valid ? joints : 0;
        output[3]=valid ? 0 : 1;
    }
    if(!valid || gid.x>=vertices) return;
    uint at=NEXORA_SKIN_VERTEX_OFFSET+gid.x*NEXORA_SKIN_VERTEX_WORDS;
    float3 p=float3(asfloat(input[at]),asfloat(input[at+1]),asfloat(input[at+2]));
    float3 n=float3(asfloat(input[at+3]),asfloat(input[at+4]),asfloat(input[at+5]));
    float4 weights=float4(asfloat(input[at+10]),asfloat(input[at+11]),asfloat(input[at+12]),asfloat(input[at+13]));
    uint4 bones=uint4(input[at+6],input[at+7],input[at+8],input[at+9]);
    float total=weights.x+weights.y+weights.z+weights.w;
    bool bad=!all(isfinite(p)) || !all(isfinite(n)) || any(abs(p)>1e6) || any(abs(n)>1e6) ||
        dot(n,n)<=1e-20 || !all(isfinite(weights)) || any(weights<0) || any(weights>1) || abs(total-1)>1e-4;
    for(uint k=0;k<4;++k) bad=bad || (weights[k]>0 && bones[k]>=joints);
    if(bad) {store(gid.x,float3(0),float3(0),2);return;}
    float3 position=float3(0), normal=float3(0);
    for(uint influence=0;influence<4;++influence) {
        if(weights[influence]==0) continue;
        uint base=NEXORA_SKIN_HEADER_WORDS+bones[influence]*NEXORA_SKIN_JOINT_WORDS;
        float4 m0=row(base),m1=row(base+4),m2=row(base+8),m3=row(base+12);
        float4 n0=row(base+16),n1=row(base+20),n2=row(base+24);
        bad=bad || !all(isfinite(m0)) || !all(isfinite(m1)) || !all(isfinite(m2)) || !all(isfinite(m3)) ||
            !all(isfinite(n0)) || !all(isfinite(n1)) || !all(isfinite(n2)) ||
            any(abs(m0)>1e6) || any(abs(m1)>1e6) || any(abs(m2)>1e6) ||
            any(abs(n0)>1e6) || any(abs(n1)>1e6) || any(abs(n2)>1e6) ||
            any(m3!=float4(0,0,0,1)) || n0.w!=0 || n1.w!=0 || n2.w!=0;
        float4 point=float4(p,1);
        position+=weights[influence]*float3(dot(m0,point),dot(m1,point),dot(m2,point));
        normal+=weights[influence]*float3(dot(n0.xyz,n),dot(n1.xyz,n),dot(n2.xyz,n));
    }
    float lengthSquared=dot(normal,normal);
    if(bad || !all(isfinite(position)) || !all(isfinite(normal)) || !isfinite(lengthSquared)) {
        store(gid.x,float3(0),float3(0),2);return;
    }
    bool degenerate=lengthSquared<=1e-20;
    store(gid.x,position,degenerate ? float3(0) : normal/sqrt(lengthSquared),degenerate ? 1 : 0);
}
