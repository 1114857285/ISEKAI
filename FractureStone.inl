// AI_NAV_FRACTURE_STONE. Included next to the ordinary flat primitives.
// Recover the boundary of each small, non-coplanar vertex set once. No
// per-hit mesh streaming or pre-authored collapse sequence is required.
#include "Res/fracture_stone.hlsli"
PrimitiveMeshData BuildFractureStone(const PrimitiveMeshBuildDesc& desc) {
    const auto variant=uint32_t(desc.kind)-uint32_t(PrimitiveMeshKind::FractureSpall);
    const auto* shape=rockVertices+variant*12u;
    const auto s=desc.size;
    XMFLOAT3 p[12];
    for(unsigned k=0;k<12;++k)p[k]={shape[k].x*s.x,shape[k].y*s.y,shape[k].z*s.z};
    PrimitiveMeshData mesh;
    for(unsigned a=0;a<10;++a)
    for(unsigned b=a+1;b<11;++b)
    for(unsigned c=b+1;c<12;++c) {
        const auto pa=XMLoadFloat3(shape+a);
        const auto n=XMVector3Cross(XMVectorSubtract(XMLoadFloat3(shape+b),pa),
                                    XMVectorSubtract(XMLoadFloat3(shape+c),pa));
        bool positive=false,negative=false;
        for(unsigned k=0;k<12;++k) {
            if(k==a||k==b||k==c)continue;
            float side=XMVectorGetX(XMVector3Dot(n,XMVectorSubtract(XMLoadFloat3(shape+k),pa)));
            positive|=side>1.e-7f;negative|=side< -1.e-7f;
            if(positive&&negative)break;
        }
        if(positive==negative)continue;
        if(negative)PushFlatTriangle(mesh,p[a],p[b],p[c]);
        else PushFlatTriangle(mesh,p[a],p[c],p[b]);
    }
    return mesh;
}
