#ifndef ISEKAI_VIRTUAL_GEOMETRY_PAGE_HLSLI
#define ISEKAI_VIRTUAL_GEOMETRY_PAGE_HLSLI

// IVG1 ABI, paired with IsekaiVirtualGeometryPages.h. Disk validation
// occurs before a page may appear in a frame's GPU page-table snapshot.
static const uint IvgInvalid=0xffffffffu;
static const uint IvgPageMagic=0x31505649u;
static const uint IvgPageHeader=16,IvgBlockHeader=36,IvgVertexStride=56;
// Shared by the command builder and amplification shader, so the GPU
// indirect ceil-divide and the final partial group have one width.
static const uint IvgAmplificationWidth=32;

uint IvgBlockBytes(uint vertices,uint triangles) {
    return (IvgBlockHeader+vertices*IvgVertexStride+triangles*3+3)&~3u;
}

uint IvgLocalIndex(ByteAddressBuffer pages,uint block,uint vertexCount,uint corner) {
    const uint base=block+IvgBlockHeader;
    const uint byte=base+vertexCount*IvgVertexStride+corner;
    // IVG pads each block out to a DWORD even after the final micro-index.
    return (pages.Load(byte&~3u)>>((byte&3u)*8))&255u;
}

uint IvgVertexAddress(ByteAddressBuffer pages,uint block,uint corner) {
    const uint vertexCount=pages.Load(block+8)&65535u;
    return block+IvgBlockHeader+IvgLocalIndex(pages,block,vertexCount,corner)*IvgVertexStride;
}

struct IvgPulledVertex {
    float4 position;
    float4 uv;
    float3 normal;
    float4 tangent;
};
IvgPulledVertex IvgReadVertex(ByteAddressBuffer pages,uint vertexAddress) {
    IvgPulledVertex v;
    v.position=float4(asfloat(pages.Load3(vertexAddress)),1);
    v.normal=asfloat(pages.Load3(vertexAddress+12));
    v.tangent=asfloat(pages.Load4(vertexAddress+24));
    v.uv=asfloat(pages.Load4(vertexAddress+40));
    return v;
}

#endif
