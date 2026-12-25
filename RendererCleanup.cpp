/*
Interview Review Notes / 面接レビュー注釈
JP: レンダリング系サブシステムです。AI 証拠化では最終画面だけでなく、段階別の描画情報も参照対象になります。
EN: Rendering subsystem. AI evidence can refer to staged render data, not only final screenshots.
Focus: rendering subsystem.
*/

#include "RendererCleanup.h"

#include "Material.h"
#include "Mesh.h"
#include "Node.h"
#include "Utils.h"
#include <algorithm>
#include <vector>

namespace {
template<typename T>
void DeferredReleaseGpuObject(T*& object, const char* tag) {
	DeferredReleaseAndNull(object, tag);
}

void ReleaseMat4UniformBufferGpu(Mat4UniformBufferData* buffer) {
	if (!buffer) {
		return;
	}
	buffer->ReleaseOwnedGpuResources("RendererCleanup.Mat4UniformBuffer");
}

void ReleaseVec4UniformBufferGpu(Vec4UniformBufferData* buffer) {
	if (!buffer) {
		return;
	}
	buffer->ReleaseOwnedGpuResources("RendererCleanup.Vec4UniformBuffer");
}

void ReleaseMaterialGpu(Material* material) {
	if (!material) {
		return;
	}
	material->ReleaseOwnedGpuResources("RendererCleanup.Material");
	ReleaseVec4UniformBufferGpu(material->mVec4s);
}

void ReleaseStaticMeshGpu(StaticMeshComponent* mesh) {
	if (!mesh) {
		return;
	}
	mesh->ReleaseOwnedGpuResources("RendererCleanup.StaticMesh");
}

void ReleaseSkinedMeshGpu(SkinedMeshComponent* mesh) {
	if (!mesh) {
		return;
	}
	mesh->ReleaseOwnedGpuResources("RendererCleanup.SkinnedMesh");
}
}

void DeleteMat4UniformBufferCpu(Mat4UniformBufferData*& buffer) {
	ReleaseMat4UniformBufferGpu(buffer);
	delete buffer;
	buffer = nullptr;
}

void DeleteMaterialCpu(Material*& material) {
	if (!material) {
		return;
	}
	ReleaseMaterialGpu(material);
	delete material->mVec4s;
	material->mVec4s = nullptr;
	delete material;
	material = nullptr;
}

void DeleteMaterialListCpu(std::vector<Material*>& materials, Material* skipMaterial) {
	std::vector<Material*> deleted;
	for (Material*& material : materials) {
		if (!material || material == skipMaterial) {
			material = nullptr;
			continue;
		}
		if (std::find(deleted.begin(), deleted.end(), material) == deleted.end()) {
			Material* owned = material;
			DeleteMaterialCpu(owned);
			deleted.push_back(material);
		}
		material = nullptr;
	}
	materials.clear();
}

void DeleteStaticMeshComponentCpu(StaticMeshComponent*& mesh) {
	if (!mesh) {
		return;
	}
	ReleaseStaticMeshGpu(mesh);
	if (mesh->mVertexData) {
		if (mesh->mVertexDataSize == sizeof(StaticMeshVertexDataEx)) {
			delete[] reinterpret_cast<StaticMeshVertexDataEx*>(mesh->mVertexData);
		}
		else {
			delete[] mesh->mVertexData;
		}
		mesh->mVertexData = nullptr;
	}
	for (auto& subMeshPair : mesh->mSubMeshes) {
		D3D12SubMesh* subMesh = subMeshPair.second;
		if (!subMesh) {
			continue;
		}
		delete[] subMesh->mIndexes;
		subMesh->mIndexes = nullptr;
		delete subMesh;
	}
	mesh->mSubMeshes.clear();
	Material* material = mesh->mMaterial;
	DeleteMaterialCpu(material);
	mesh->mMaterial = nullptr;
	delete mesh;
	mesh = nullptr;
}

void DeleteSkinedMeshComponentCpu(SkinedMeshComponent*& mesh) {
	if (!mesh) {
		return;
	}
	ReleaseSkinedMeshGpu(mesh);
	for (SkinedMeshSubMesh*& subMesh : mesh->mSubMeshes) {
		if (!subMesh) {
			continue;
		}
		delete[] subMesh->mVertexData;
		subMesh->mVertexData = nullptr;
		delete[] subMesh->mIndexes;
		subMesh->mIndexes = nullptr;
		delete subMesh->mPipelineStateObject;
		subMesh->mPipelineStateObject = nullptr;
		delete subMesh;
		subMesh = nullptr;
	}
	mesh->mSubMeshes.clear();
	for (AnimationFrame*& frame : mesh->mAnimationFrames) {
		delete frame;
		frame = nullptr;
	}
	mesh->mAnimationFrames.clear();
	mesh->mCurrentAnimationFrame = nullptr;
	delete mesh;
	mesh = nullptr;
}

void DeleteNodeCpu(Node*& node) {
	if (!node) {
		return;
	}
	DeleteStaticMeshComponentCpu(node->mStaticMeshComponent);
	DeleteSkinedMeshComponentCpu(node->mSkinedMeshComponent);
	DeleteMat4UniformBufferCpu(node->mMat4UniformBufferData);
	delete node;
	node = nullptr;
}
