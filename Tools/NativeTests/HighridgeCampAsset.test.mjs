import { test } from "node:test";
import assert from "node:assert/strict";
import { createHash } from "node:crypto";
import { readFileSync } from "node:fs";

const dir = new URL("../../Res/IsekaiSandbox/AssetCandidates/HighridgeCamp20261127/", import.meta.url);
const bytes = readFileSync(new URL("highridge_camp.glb", dir));
const manifest = JSON.parse(readFileSync(new URL("art-source.json", dir), "utf8"));
const jsonBytes = bytes.readUInt32LE(12);
const gltf = JSON.parse(bytes.toString("utf8", 20, 20 + jsonBytes));
const binary = 28 + jsonBytes;

function vertex(n, index) {
    const a = gltf.accessors[n];
    const v = gltf.bufferViews[a.bufferView];
    assert.equal(a.componentType, 5126);
    const start = binary + (v.byteOffset ?? 0) + (a.byteOffset ?? 0) + index * (v.byteStride ?? 12);
    return [0, 4, 8].map(offset => bytes.readFloatLE(start + offset));
}

function indices(n) {
    const a = gltf.accessors[n], v = gltf.bufferViews[a.bufferView];
    const start = binary + (v.byteOffset ?? 0) + (a.byteOffset ?? 0);
    assert.ok([5123,5125].includes(a.componentType));
    return Array.from({ length:a.count }, (_, i) => a.componentType===5123 ?
        bytes.readUInt16LE(start+2*i) : bytes.readUInt32LE(start+4*i));
}

function checkClear(label, lower, upper) {
    for (const mesh of gltf.meshes) for (const p of mesh.primitives) {
        const ids = indices(p.indices);
        for (let i=0;i<ids.length;i+=3) {
            const triangle = ids.slice(i,i+3).map(id => vertex(p.attributes.POSITION,id));
            const overlap = lower.every((min, axis) => Math.max(...triangle.map(v=>v[axis]))>min &&
                Math.min(...triangle.map(v=>v[axis]))<upper[axis]);
            assert.ok(!overlap, `${label}: ${mesh.name} model triangles intrude into the standing corridor`);
        }
    }
}

test("native camp GLB has the exact manifest, PBR materials and bounded authored detail", () => {
    assert.equal(bytes.toString("ascii",0,4),"glTF");
    assert.equal(bytes.readUInt32LE(4),2);
    assert.equal(bytes.readUInt32LE(8),bytes.length);
    assert.equal(createHash("sha256").update(bytes).digest("hex"),manifest.sha256);
    assert.equal(manifest.units,"m");
    const parts = gltf.nodes.filter(n=>n.mesh!==undefined);
    assert.deepEqual(parts.map(n=>n.name),Object.keys(manifest.parts));
    assert.ok(parts.every(n=>n.extras.purpose===manifest.parts[n.name]));
    assert.ok(parts.some(n=>n.name==="supply_gallery_rack"));
    const primitives=gltf.meshes.flatMap(m=>m.primitives);
    const triangles=primitives.reduce((sum,p)=>sum+gltf.accessors[p.indices].count/3,0);
    assert.equal(triangles,manifest.triangles);
    assert.ok(triangles<=3500);
    assert.ok(gltf.images.every(i=>i.bufferView!==undefined && !i.uri));
    for (const p of primitives) {
        const uv=gltf.accessors[p.attributes.TEXCOORD_0];
        assert.equal(uv.type,"VEC2");
        assert.equal(uv.count,gltf.accessors[p.attributes.POSITION].count);
    }
    for (const m of gltf.materials) {
        assert.ok(m.pbrMetallicRoughness.baseColorTexture && m.normalTexture && m.occlusionTexture);
        assert.equal(m.occlusionTexture.index,m.pbrMetallicRoughness.metallicRoughnessTexture.index);
    }
});

test("the actual timber and canvas do not occupy either standing corridor", () => {
    // This independent conservative triangle-AABB check uses the exported
    // asset, not the collider boxes. Y includes a .36 m terrain allowance.
    checkClear("western east-west bay",[-15.65,-.08,3.38],[-8,2.16,5.78]);
    checkClear("eastern north-south shed",[10.78,-.08,-4],[12.78,2.16,4]);
});
