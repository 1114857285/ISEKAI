/*
Interview Review Notes / 面接レビュー注釈
JP: この shader は最終画面だけでなく、AI が参照する visual evidence の品質にも影響します。
EN: This shader affects not only the final image but also the visual evidence consumed by AI review.
Focus: render shader.
*/
#ifndef DX12_GLTF_SHADER_SKIN_PROBE
#define DX12_GLTF_SHADER_SKIN_PROBE 0
#endif
#include "gltf_surface_vertex.hlsli"

struct VertexData{
    float4 position:POSITION;
    float4 texcoord:TEXCOORD0;
    float4 normal:NORMAL;
    float4 tangent:TANGENT;
    float4 bone:BONE;
    float4 weights:WEIGHTS;
};
cbuffer X:register(b0){
    row_major float4x4 ProjectionMatrix;
    row_major float4x4 ViewMatrix;
    row_major float4x4 ModelMatrix;
    row_major float4x4 ITModelMatrix;
    float4 InstanceTintLinear;
};
cbuffer BoneData:register(b1){
    float4 BoneRows[1024];
};

float4 GetBoneRow(uint boneIndex,uint rowIndex){
    return BoneRows[boneIndex*4+rowIndex];
}

float4x4 LoadBoneMatrix(uint boneIndex){
    // BoneRows stores one row-vector matrix per joint. Build the matrix with
    // explicit scalars so HLSL constructor packing cannot reinterpret the rows.
    float4 r0=GetBoneRow(boneIndex,0);
    float4 r1=GetBoneRow(boneIndex,1);
    float4 r2=GetBoneRow(boneIndex,2);
    float4 r3=GetBoneRow(boneIndex,3);
    return float4x4(
        r0.x,r0.y,r0.z,r0.w,
        r1.x,r1.y,r1.z,r1.w,
        r2.x,r2.y,r2.z,r2.w,
        r3.x,r3.y,r3.z,r3.w);
}

float Bone14(uint boneIndex){return GetBoneRow(boneIndex,0).w;}
float Bone33(uint boneIndex){return GetBoneRow(boneIndex,2).z;}
float Bone41(uint boneIndex){return GetBoneRow(boneIndex,3).x;}
float Bone42(uint boneIndex){return GetBoneRow(boneIndex,3).y;}
float Bone43(uint boneIndex){return GetBoneRow(boneIndex,3).z;}
float Bone44(uint boneIndex){return GetBoneRow(boneIndex,3).w;}

VertexOutput main(VertexData v){
    // GPU skinning: blend bone transforms
    float4 sp=float4(0,0,0,0);
    float4 sn=float4(0,0,0,0);
    float4 st=float4(0,0,0,0);
    float totalWeight=0.0f;
    for(int j=0;j<4;j++){
        float w=v.weights[j];
        if(w<=0)continue;
        uint boneIndex=min((uint)(v.bone[j]+0.5f),255u);
        float4x4 m=LoadBoneMatrix(boneIndex);
        sp+=mul(float4(v.position.xyz,1),m)*w;
        sn+=mul(float4(v.normal.xyz,0),m)*w;
        st+=mul(float4(v.tangent.xyz,0),m)*w;
        totalWeight+=w;
    }
    if(totalWeight<=0.000001f){
        sp=float4(v.position.xyz,1);
        sn=v.normal;
        st=float4(v.tangent.xyz,0);
    }else{
        sp.xyz/=totalWeight;
        sp.w=1.0f;
        sn.xyz/=totalWeight;
        st.xyz/=totalWeight;
    }

    // Diagnostic sentinels: slot 255 is reserved for preview-only GPU path checks.
    if(abs(Bone44(0)-1234.0f)<0.5f){
        float debugPhase=Bone41(0);
        sp.x+=80.0f;
        sp.y+=20.0f;
        sp.x+=sin(sp.y*1.7f+sp.z*0.3f+debugPhase)*5.0f;
    }
    if(abs(Bone44(255)-2345.0f)<0.5f){
        float debugOffsetA=Bone41(255);
        float debugOffsetB=Bone14(255);
        float debugOffset=abs(debugOffsetA)>abs(debugOffsetB) ? debugOffsetA : debugOffsetB;
        float targetBone=Bone42(255);
        float debugWeight=0.0f;
        for(int j=0;j<4;j++){
            debugWeight+=abs(v.bone[j]-targetBone)<0.5f ? v.weights[j] : 0.0f;
        }
        sp.x+=debugOffset*debugWeight;
    }
    if(abs(Bone44(255)-4567.0f)<0.5f){
        float targetBone=Bone42(255);
        float probeMode=Bone43(255);
        uint targetIndex=min((uint)(targetBone+0.5f),255u);
        float debugOffsetA=Bone41(targetIndex);
        float debugOffsetB=Bone14(targetIndex);
        float debugOffset=abs(debugOffsetA)>abs(debugOffsetB) ? debugOffsetA : debugOffsetB;
        float debugWeight=0.0f;
        for(int j=0;j<4;j++){
            debugWeight+=abs(v.bone[j]-targetBone)<0.5f ? v.weights[j] : 0.0f;
        }
        sp.x+=debugOffset*(probeMode>1.5f ? 1.0f : debugWeight);
    }

#if DX12_GLTF_SHADER_SKIN_PROBE
    // Compile-time probe: independent of cb2, bones, weights, and C++ upload.
    // If the visible GLB mesh is not strongly warped, this VS is not drawing it.
    sp.x += sin(sp.y * 1.7f + sp.z * 0.3f) * 5.0f;
#endif

    return MakeGltfSurfaceVertex(sp,sn.xyz,st.xyz,v.tangent.w,v.texcoord,
        ModelMatrix,ITModelMatrix,ViewMatrix,ProjectionMatrix,InstanceTintLinear.rgb);
}
