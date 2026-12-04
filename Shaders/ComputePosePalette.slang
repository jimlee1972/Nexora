#include "Nexora/RHI/SkinningABI.inc"
#include "Nexora/RHI/PoseSamplingABI.inc"
#include "Nexora/RHI/PosePaletteABI.inc"
StructuredBuffer<uint> input : register(t0);
RWStructuredBuffer<uint> output : register(u1);
RWStructuredBuffer<uint> sampled : register(u2);
struct Affine { float4 a,b,c; };
Affine identity() { Affine m;m.a=float4(1,0,0,0);m.b=float4(0,1,0,0);m.c=float4(0,0,1,0);return m; }
bool finiteMatrix(Affine m) {
    return all(isfinite(m.a)) && all(isfinite(m.b)) && all(isfinite(m.c)) &&
        all(abs(m.a)<=1e6) && all(abs(m.b)<=1e6) && all(abs(m.c)<=1e6);
}
float4 productRow(float4 a,Affine b) {
    return float4(dot(a.xyz,float3(b.a.x,b.b.x,b.c.x)),dot(a.xyz,float3(b.a.y,b.b.y,b.c.y)),
        dot(a.xyz,float3(b.a.z,b.b.z,b.c.z)),dot(a.xyz,float3(b.a.w,b.b.w,b.c.w))+a.w);
}
Affine product(Affine a,Affine b) { Affine m;m.a=productRow(a.a,b);m.b=productRow(a.b,b);m.c=productRow(a.c,b);return m; }
float4 inputRow(uint at) {return float4(asfloat(input[at]),asfloat(input[at+1]),asfloat(input[at+2]),asfloat(input[at+3]));}
Affine local(uint bone,inout bool bad) {
    uint at=NEXORA_POSE_OUTPUT_HEADER_WORDS+bone*NEXORA_POSE_OUTPUT_JOINT_WORDS;
    float3 t=float3(asfloat(sampled[at]),asfloat(sampled[at+1]),asfloat(sampled[at+2]));
    float4 q=float4(asfloat(sampled[at+3]),asfloat(sampled[at+4]),asfloat(sampled[at+5]),asfloat(sampled[at+6]));
    float3 s=float3(asfloat(sampled[at+7]),asfloat(sampled[at+8]),asfloat(sampled[at+9]));
    float norm=dot(q,q);
    bad=bad || !all(isfinite(t)) || !all(isfinite(q)) || !all(isfinite(s)) || any(abs(t)>1e6) ||
        any(s<1e-6) || any(s>1e6) || !isfinite(norm) || abs(sqrt(norm)-1)>0.001 ||
        sampled[at+10]!=0 || sampled[at+11]!=0;
    if(bad) return identity();
    q/=sqrt(norm);
    if(bone==0)t=float3(asfloat(input[8]),asfloat(input[9]),asfloat(input[10]));
    float xx=q.x*q.x,yy=q.y*q.y,zz=q.z*q.z,xy=q.x*q.y,xz=q.x*q.z,yz=q.y*q.z,
        wx=q.w*q.x,wy=q.w*q.y,wz=q.w*q.z;
    Affine m;
    m.a=float4((1-2*(yy+zz))*s.x,2*(xy-wz)*s.y,2*(xz+wy)*s.z,t.x);
    m.b=float4(2*(xy+wz)*s.x,(1-2*(xx+zz))*s.y,2*(yz-wx)*s.z,t.y);
    m.c=float4(2*(xz-wy)*s.x,2*(yz+wx)*s.y,(1-2*(xx+yy))*s.z,t.z);
    return m;
}
void storeJoint(uint joint,Affine m,bool bad) {
    float3 co0=cross(m.b.xyz,m.c.xyz),co1=cross(m.c.xyz,m.a.xyz),co2=cross(m.a.xyz,m.b.xyz);
    float determinant=dot(m.a.xyz,co0);
    bad=bad || !finiteMatrix(m) || !isfinite(determinant) || determinant==0;
    float3 n0=float3(0),n1=float3(0),n2=float3(0);
    if(!bad) {
        n0=co0/determinant;n1=co1/determinant;n2=co2/determinant;
        bad=!all(isfinite(n0)) || !all(isfinite(n1)) || !all(isfinite(n2)) ||
            any(abs(n0)>1e6) || any(abs(n1)>1e6) || any(abs(n2)>1e6);
    }
    uint at=NEXORA_SKIN_HEADER_WORDS+joint*NEXORA_SKIN_JOINT_WORDS;
    if(bad) {
        for(uint c=0;c<NEXORA_SKIN_JOINT_WORDS;++c)output[at+c]=0;
        output[at]=0x7fc00000; // Existing skinning flags2 refusal for every referencing vertex.
        return;
    }
    for(uint c=0;c<4;++c){output[at+c]=asuint(m.a[c]);output[at+4+c]=asuint(m.b[c]);output[at+8+c]=asuint(m.c[c]);}
    output[at+12]=0;output[at+13]=0;output[at+14]=0;output[at+15]=asuint(1.0);
    for(uint c=0;c<3;++c){output[at+16+c]=asuint(n0[c]);output[at+20+c]=asuint(n1[c]);output[at+24+c]=asuint(n2[c]);}
    output[at+19]=0;output[at+23]=0;output[at+27]=0;
}
[shader("compute")]
[numthreads(1,1,1)]
void computeMain(uint3 gid:SV_DispatchThreadID) {
    uint joints=input[2],vertices=input[3];
    float3 root=float3(asfloat(input[8]),asfloat(input[9]),asfloat(input[10]));
    bool valid=input[0]==NEXORA_PALETTE_INPUT_MAGIC && input[1]==NEXORA_PALETTE_ABI_VERSION &&
        joints>0 && joints<=NEXORA_SKIN_MAX_JOINTS && vertices>0 && vertices<=NEXORA_SKIN_MAX_VERTICES &&
        input[4]==NEXORA_PALETTE_INPUT_WORDS && input[5]==NEXORA_SKIN_INPUT_WORDS &&
        input[6]==NEXORA_POSE_OUTPUT_WORDS && input[7]==0 && input[11]==0 && all(isfinite(root)) && all(abs(root)<=1e6) &&
        sampled[0]==NEXORA_POSE_OUTPUT_MAGIC && sampled[1]==joints && sampled[2]==NEXORA_POSE_ABI_VERSION && sampled[3]==0;
    if(gid.x==0) {
        output[0]=valid?NEXORA_SKIN_INPUT_MAGIC:0;output[1]=NEXORA_SKIN_ABI_VERSION;
        output[2]=valid?vertices:0;output[3]=valid?joints:0;
        output[4]=NEXORA_SKIN_INPUT_WORDS;output[5]=NEXORA_SKIN_OUTPUT_WORDS;output[6]=0;output[7]=0;
    }
    if(!valid)return;
    if(gid.x<vertices) {
        uint source=NEXORA_PALETTE_VERTEX_OFFSET+gid.x*NEXORA_SKIN_VERTEX_WORDS;
        uint target=NEXORA_SKIN_VERTEX_OFFSET+gid.x*NEXORA_SKIN_VERTEX_WORDS;
        for(uint c=0;c<NEXORA_SKIN_VERTEX_WORDS;++c)output[target+c]=input[source+c];
    }
    if(gid.x>=joints)return;
    uint chain[NEXORA_PALETTE_MAX_DEPTH],depth=0,current=gid.x;bool bad=false;
    while(depth<NEXORA_PALETTE_MAX_DEPTH) {
        chain[depth++]=current;
        uint at=NEXORA_PALETTE_HEADER_WORDS+current*NEXORA_PALETTE_JOINT_WORDS;
        uint parent=input[at];
        bad=bad || input[at+1]!=0 || input[at+2]!=0 || input[at+3]!=0;
        if(current==0) {bad=bad || parent!=0xffffffff;break;}
        if(parent>=current) {bad=true;break;}
        current=parent;
    }
    bad=bad || chain[depth-1]!=0;
    Affine m=identity();
    for(uint n=depth;n>0;--n){m=product(m,local(chain[n-1],bad));bad=bad || !finiteMatrix(m);}
    uint bind=NEXORA_PALETTE_HEADER_WORDS+gid.x*NEXORA_PALETTE_JOINT_WORDS+4;
    Affine inverse;inverse.a=inputRow(bind);inverse.b=inputRow(bind+4);inverse.c=inputRow(bind+8);
    bad=bad || !finiteMatrix(inverse) || any(inputRow(bind+12)!=float4(0,0,0,1));
    storeJoint(gid.x,product(m,inverse),bad);
}
