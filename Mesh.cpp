/*
Interview Review Notes / 面接レビュー注釈
JP: アセットとコンテンツの読み込み層です。デモ時も元アセットを壊さないことを安全条件にしています。
EN: Asset and content loading layer. Demo workflows keep original assets non-mutated as a safety rule.
Focus: asset and content pipeline.
*/

#include "utils.h"
#include "Direct3D12.h"
#include "GpuResourceManager.h"
#include "Mesh.h"
#include "CgltfLoader.h"
#include "IsekaiSiegeAssetLoadTrace.h"
#include "RuntimeEnvironment.h"
#include "UploadManager.h"
#include <algorithm>
#include <cfloat>
#include <cctype>
#include <chrono>
#include <cmath>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#ifndef DX12_CGLTF_RENDERITEM_LOG
#define DX12_CGLTF_RENDERITEM_LOG 0
#endif

namespace {
bool IsStaticMeshGpuOwnerManaged(GpuResourceOwnerKind owner) {
	return owner == GpuResourceOwnerKind::SceneOwned ||
		owner == GpuResourceOwnerKind::FeatureOwned ||
		owner == GpuResourceOwnerKind::Temporary;
}

std::string MakeStaticMeshReleaseTag(const char* reason, const char* resourceName) {
	std::string tag = (reason && reason[0] != '\0') ? reason : "StaticMesh";
	tag += ".";
	tag += resourceName ? resourceName : "Buffer";
	return tag;
}

GpuResourceHandle RegisterStaticMeshBuffer(ID3D12Resource* buffer,
	GpuResourceOwnerKind owner,
	UINT64 byteSize,
	const char* tag,
	const wchar_t* debugName) {
	if (!buffer) {
		return {};
	}
	if (byteSize == 0) {
		GpuResourceRecord record = {};
		if (TryGetGpuResourceRecord(buffer, record)) {
			byteSize = record.byteSize;
		}
	}
	return RegisterGpuResource(buffer,
		GpuResourceCategory::Buffer,
		owner,
		byteSize,
		tag,
		debugName);
}

void ResetStaticMeshCpuData(StaticMeshComponent* mesh) {
	if (!mesh) {
		return;
	}
	mesh->ReleaseOwnedGpuResources("StaticMesh.ResetCpuData");
	if (mesh->mVertexData) {
		if (mesh->mVertexDataSize == sizeof(StaticMeshVertexDataEx)) {
			delete[] reinterpret_cast<StaticMeshVertexDataEx*>(mesh->mVertexData);
		}
		else {
			delete[] mesh->mVertexData;
		}
	}
	mesh->mVertexData = nullptr;
	mesh->mVertexCount = 0;
	mesh->mVertexDataSize = 0;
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
}

bool BuildStaticMeshGpuBuffers(
	StaticMeshComponent* mesh,
	ID3D12GraphicsCommandList* cmd,
	D3D12SubMesh* submesh,
	int vertexBufferSize,
	const char* tag,
	const wchar_t* debugName) {
	if (!mesh || !cmd || !submesh || !mesh->mVertexData || mesh->mVertexCount <= 0 || vertexBufferSize <= 0) {
		return false;
	}
	const int indexBufferSize = sizeof(unsigned int) * submesh->mIndexCount;
	submesh->mIBO = GenBufferObject(cmd, submesh->mIndexes, indexBufferSize, D3D12_RESOURCE_STATE_INDEX_BUFFER);
	if (!submesh->mIBO) {
		printf("[StaticMesh] Failed to create index buffer: %s\n", tag ? tag : "<generated>");
		return false;
	}
	submesh->mIBO->SetName(L"Index Buffer");
	submesh->mIBOView.BufferLocation = submesh->mIBO->GetGPUVirtualAddress();
	submesh->mIBOView.SizeInBytes = indexBufferSize;
	submesh->mIBOView.Format = DXGI_FORMAT_R32_UINT;
	submesh->SetGpuOwnerKind(mesh->mGpuOwnerKind);

	mesh->mVBO = GenBufferObject(cmd, mesh->mVertexData, vertexBufferSize, D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER);
	if (!mesh->mVBO) {
		printf("[StaticMesh] Failed to create vertex buffer: %s\n", tag ? tag : "<generated>");
		return false;
	}
	mesh->mVBO->SetName(debugName ? debugName : L"Vertex Buffer");
	mesh->mVBOHandle = RegisterStaticMeshBuffer(mesh->mVBO,
		mesh->mGpuOwnerKind,
		vertexBufferSize,
		tag ? tag : "StaticMeshVBO",
		debugName ? debugName : L"Static Mesh Vertex Buffer");

	mesh->mVBOView.BufferLocation = mesh->mVBO->GetGPUVirtualAddress();
	mesh->mVBOView.StrideInBytes = mesh->mVertexDataSize;
	mesh->mVBOView.SizeInBytes = vertexBufferSize;
	return true;
}

bool IsSkinnedMeshGpuOwnerManaged(GpuResourceOwnerKind owner) {
	return owner == GpuResourceOwnerKind::SceneOwned ||
		owner == GpuResourceOwnerKind::FeatureOwned ||
		owner == GpuResourceOwnerKind::Temporary;
}

std::string MakeSkinnedMeshReleaseTag(const char* reason, const char* resourceName) {
	std::string tag = (reason && reason[0] != '\0') ? reason : "SkinnedSubMesh";
	tag += ".";
	tag += resourceName ? resourceName : "Buffer";
	return tag;
}

GpuResourceHandle RegisterSkinnedMeshBuffer(ID3D12Resource* buffer,
	GpuResourceOwnerKind owner,
	UINT64 byteSize,
	const char* tag,
	const wchar_t* debugName) {
	if (!buffer) {
		return {};
	}
	if (byteSize == 0) {
		GpuResourceRecord record = {};
		if (TryGetGpuResourceRecord(buffer, record)) {
			byteSize = record.byteSize;
		}
	}
	return RegisterGpuResource(buffer,
		GpuResourceCategory::Buffer,
		owner,
		byteSize,
		tag,
		debugName);
}

std::string CanonicalizeExternalAnimationClipName(std::string name) {
	std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) {
		return static_cast<char>(std::tolower(c));
	});
	while (name.size() > 4 &&
		name[name.size() - 4] == '.' &&
		std::isdigit(static_cast<unsigned char>(name[name.size() - 3])) &&
		std::isdigit(static_cast<unsigned char>(name[name.size() - 2])) &&
		std::isdigit(static_cast<unsigned char>(name[name.size() - 1]))) {
		name.resize(name.size() - 4);
	}
	const size_t skMarker = name.find("_sk_");
	if (skMarker != std::string::npos) {
		name.resize(skMarker);
	}
	return name;
}

bool HasRuntimeClipWithCanonicalName(
	const std::vector<CgltfRuntimeAnimationClipData>& clips,
	const std::string& name,
	float duration) {
	const std::string canonical = CanonicalizeExternalAnimationClipName(name);
	for (const CgltfRuntimeAnimationClipData& clip : clips) {
		if (CanonicalizeExternalAnimationClipName(clip.name) == canonical &&
			std::fabs(clip.duration - duration) < 0.02f) {
			return true;
		}
	}
	return false;
}

std::string ExternalAnimationFileStem(const wchar_t* filePath) {
	if (!filePath || filePath[0] == L'\0') {
		return {};
	}
	const wchar_t* begin = filePath;
	for (const wchar_t* scan = filePath; *scan; ++scan) {
		if (*scan == L'/' || *scan == L'\\') {
			begin = scan + 1;
		}
	}
	const wchar_t* end = begin;
	for (const wchar_t* scan = begin; *scan; ++scan) {
		if (*scan == L'.') {
			end = scan;
		}
	}
	std::string stem;
	for (const wchar_t* scan = begin; scan < end; ++scan) {
		const wchar_t ch = *scan;
		stem.push_back(ch >= 0 && ch <= 127 ? static_cast<char>(ch) : '_');
	}
	return stem;
}

bool IsGenericExternalAnimationName(const std::string& name) {
	const std::string canonical = CanonicalizeExternalAnimationClipName(name);
	if (canonical.empty()) {
		return true;
	}
	return canonical.find("mixamo.com") != std::string::npos ||
		canonical == "armature" ||
		canonical == "armature|layer0" ||
		canonical == "armature|mixamo.com|layer0" ||
		canonical == "scene" ||
		canonical == "animation" ||
		canonical == "take 001";
}

std::string NormalizeAnimationSelectionKey(std::string name) {
	std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) {
		if (std::isalnum(c)) {
			return static_cast<char>(std::tolower(c));
		}
		return '_';
	});
	std::string collapsed;
	collapsed.reserve(name.size());
	bool lastUnderscore = false;
	for (unsigned char c : name) {
		if (c == '_') {
			if (!lastUnderscore) {
				collapsed.push_back('_');
			}
			lastUnderscore = true;
		}
		else {
			collapsed.push_back(static_cast<char>(c));
			lastUnderscore = false;
		}
	}
	while (!collapsed.empty() && collapsed.front() == '_') {
		collapsed.erase(collapsed.begin());
	}
	while (!collapsed.empty() && collapsed.back() == '_') {
		collapsed.pop_back();
	}
	while (true) {
		size_t underscore = collapsed.rfind('_');
		if (underscore == std::string::npos || underscore + 1 >= collapsed.size()) {
			break;
		}
		bool trailingDigits = true;
		for (size_t i = underscore + 1; i < collapsed.size(); ++i) {
			if (!std::isdigit(static_cast<unsigned char>(collapsed[i]))) {
				trailingDigits = false;
				break;
			}
		}
		if (!trailingDigits) {
			break;
		}
		collapsed.resize(underscore);
	}
	return collapsed;
}

int ScoreExternalAnimationNameAgainstFileStem(const std::string& fileStem, const std::string& rawName) {
	const std::string canonicalStem = NormalizeAnimationSelectionKey(fileStem);
	const std::string canonicalRaw = NormalizeAnimationSelectionKey(rawName);
	if (canonicalStem.empty() || canonicalRaw.empty()) {
		return -1;
	}
	if (canonicalRaw == canonicalStem) {
		return 100;
	}
	if (canonicalRaw.rfind(canonicalStem + "_", 0) == 0) {
		return 95;
	}
	if (canonicalRaw.find(canonicalStem) != std::string::npos) {
		return 75;
	}
	if (canonicalStem.find(canonicalRaw) != std::string::npos) {
		return 60;
	}
	return -1;
}

int FindPreferredExternalAnimationIndex(
	const wchar_t* filePath,
	const std::vector<CgltfAnimationData>& animations) {
	const std::string fileStem = ExternalAnimationFileStem(filePath);
	if (fileStem.empty() || animations.size() <= 1) {
		return -1;
	}
	int bestIndex = -1;
	int bestScore = -1;
	for (size_t i = 0; i < animations.size(); ++i) {
		const int score = ScoreExternalAnimationNameAgainstFileStem(fileStem, animations[i].name);
		if (score > bestScore) {
			bestScore = score;
			bestIndex = static_cast<int>(i);
		}
	}
	return bestScore >= 60 ? bestIndex : -1;
}

std::string MakeExternalAnimationClipName(
	const wchar_t* filePath,
	const CgltfAnimationData& animation,
	size_t animationIndex,
	size_t animationCount,
	size_t existingClipCount,
	bool forcePureFileStem = false) {
	const std::string fileStem = ExternalAnimationFileStem(filePath);
	const std::string rawName = animation.name.empty()
		? std::string("ExternalClip") + std::to_string(existingClipCount)
		: animation.name;
	if (!fileStem.empty()) {
		if (forcePureFileStem || animationCount <= 1) {
			return fileStem;
		}
		// External animation files are the stable authoring unit. Blender/Mixamo
		// often exports every clip as "Armature|mixamo.com|Layer0", so use the
		// file stem as the primary runtime key and keep meaningful animation
		// names as a searchable suffix for older state-machine hints.
		std::string sourceName = fileStem;
		if (animationCount > 1) {
			sourceName += "_";
			sourceName += std::to_string(animationIndex);
		}
		if (!IsGenericExternalAnimationName(rawName)) {
			const std::string canonicalStem = CanonicalizeExternalAnimationClipName(sourceName);
			const std::string canonicalRaw = CanonicalizeExternalAnimationClipName(rawName);
			if (!canonicalStem.empty() &&
				!canonicalRaw.empty() &&
				canonicalRaw.find(canonicalStem) == std::string::npos &&
				canonicalStem.find(canonicalRaw) == std::string::npos) {
				sourceName += "__";
				sourceName += rawName;
			}
		}
		return sourceName;
	}
	return rawName;
}

GpuResourceHandle RegisterSkinnedGpuResource(IUnknown* object,
	GpuResourceCategory category,
	GpuResourceOwnerKind owner,
	UINT64 byteSize,
	const char* tag,
	const wchar_t* debugName) {
	if (!object) {
		return {};
	}
	if (byteSize == 0) {
		GpuResourceRecord record = {};
		if (TryGetGpuResourceRecord(object, record)) {
			byteSize = record.byteSize;
		}
	}
	return RegisterGpuResource(object,
		category,
		owner,
		byteSize,
		tag,
		debugName);
}

GpuResourceHandle RegisterSkinnedDescriptorHeap(ID3D12DescriptorHeap* heap,
	GpuResourceOwnerKind owner,
	UINT descriptorCount,
	D3D12_DESCRIPTOR_HEAP_FLAGS flags,
	const char* tag,
	const wchar_t* debugName) {
	if (!heap) {
		return {};
	}
	GpuDescriptorHeapDesc desc = {};
	desc.type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
	desc.descriptorCount = descriptorCount;
	desc.flags = flags;
	desc.owner = owner;
	desc.tag = tag;
	desc.debugName = debugName;
	return RegisterDescriptorHeap(heap, desc);
}
}

void D3D12SubMesh::SetGpuOwnerKind(GpuResourceOwnerKind owner) {
	mGpuOwnerKind = owner;
	if (mIBO) {
		mIBOHandle = RegisterStaticMeshBuffer(mIBO,
			mGpuOwnerKind,
			mIBOView.SizeInBytes,
			"StaticMeshIBO",
			L"Static Mesh Index Buffer");
	}
}

GpuResourceOwnerKind D3D12SubMesh::GetGpuOwnerKind() const {
	return mGpuOwnerKind;
}

GpuResourceHandle D3D12SubMesh::GetIBOHandle() const {
	return mIBOHandle;
}

void D3D12SubMesh::ReleaseOwnedGpuResources(const char* reason) {
	if (!mIBO) {
		mIBOHandle = {};
		return;
	}
	if (IsStaticMeshGpuOwnerManaged(mGpuOwnerKind)) {
		const std::string tag = MakeStaticMeshReleaseTag(reason, "IBO");
		ReleaseD3D12ObjectAfterGpuIdle(mIBO, tag.c_str());
	}
	mIBO = nullptr;
	mIBOHandle = {};
}

StaticMeshComponent::StaticMeshComponent() {
	mVertexData = nullptr;
	mVertexCount = 0;
	mVertexDataSize = 0;
	mVBO = nullptr;
	mVBOHandle = {};
	mGpuOwnerKind = GpuResourceOwnerKind::FeatureOwned;
	mMaterial = nullptr;
}
void StaticMeshComponent::SetPosition(int index, float x, float y, float z, float w) {
	mVertexData[index].mPosition.x = x;
	mVertexData[index].mPosition.y = y;
	mVertexData[index].mPosition.z = z;
	mVertexData[index].mPosition.w = w;
}
void StaticMeshComponent::SetTexcoord(int index, float x, float y, float z, float w) {
	mVertexData[index].mTexcoord.x = x;
	mVertexData[index].mTexcoord.y = y;
	mVertexData[index].mTexcoord.z = z;
	mVertexData[index].mTexcoord.w = w;
}
void StaticMeshComponent::SetNormal(int index, float x, float y, float z, float w) {
	mVertexData[index].mNormal.x = x;
	mVertexData[index].mNormal.y = y;
	mVertexData[index].mNormal.z = z;
	mVertexData[index].mNormal.w = w;
}
bool StaticMeshComponent::InitFromFile(ID3D12GraphicsCommandList* inCmdList, const char* inFilePath) {
	ReleaseOwnedGpuResources("StaticMesh.InitFromFile");
	ResetStaticMeshCpuData(this);
	FILE* pFile = nullptr;
	errno_t err = fopen_s(&pFile, inFilePath, "rb");
	if (err != 0 || !pFile) {
		printf("[StaticMesh] Missing asset: %s\n", inFilePath ? inFilePath : "<null>");
		return false;
	}
	int temp = 0;
	if (fread(&temp, sizeof(int), 1, pFile) != 1 || temp <= 0) {
		fclose(pFile);
		printf("[StaticMesh] Invalid vertex count: %s\n", inFilePath ? inFilePath : "<null>");
		return false;
	}
	mVertexCount = temp;
	mVertexData = new StaticMeshVertexData[mVertexCount];
	mVertexDataSize = sizeof(StaticMeshVertexData);
	if (fread(mVertexData, sizeof(StaticMeshVertexData), mVertexCount, pFile) != static_cast<size_t>(mVertexCount) ||
		fread(&temp, sizeof(int), 1, pFile) != 1 ||
		temp <= 0 || temp >= 256) {
		fclose(pFile);
		ResetStaticMeshCpuData(this);
		printf("[StaticMesh] Invalid vertex/submesh data: %s\n", inFilePath ? inFilePath : "<null>");
		return false;
	}
	char submeshName[256] = { 0 };
	if (fread(submeshName, 1, temp, pFile) != static_cast<size_t>(temp) ||
		fread(&temp, sizeof(int), 1, pFile) != 1 ||
		temp <= 0) {
		fclose(pFile);
		ResetStaticMeshCpuData(this);
		printf("[StaticMesh] Invalid index metadata: %s\n", inFilePath ? inFilePath : "<null>");
		return false;
	}
	D3D12SubMesh* submesh = new D3D12SubMesh;
	submesh->mIndexCount = temp;
	submesh->mIndexes = new unsigned int[submesh->mIndexCount];
	if (fread(submesh->mIndexes, sizeof(unsigned int), submesh->mIndexCount, pFile) != static_cast<size_t>(submesh->mIndexCount)) {
		delete[] submesh->mIndexes;
		delete submesh;
		fclose(pFile);
		ResetStaticMeshCpuData(this);
		printf("[StaticMesh] Invalid index data: %s\n", inFilePath ? inFilePath : "<null>");
		return false;
	}
	fclose(pFile);

	mSubMeshes.insert(std::pair<std::string, D3D12SubMesh*>(submeshName, submesh));
	const int vertexBufferSize = sizeof(StaticMeshVertexData) * mVertexCount;
	if (!BuildStaticMeshGpuBuffers(this, inCmdList, submesh, vertexBufferSize, "StaticMeshVBO", L"Static Mesh Vertex Buffer")) {
		ReleaseOwnedGpuResources("StaticMesh.InitFromFileFailed");
		mSubMeshes.erase(submeshName);
		delete[] submesh->mIndexes;
		delete submesh;
		ResetStaticMeshCpuData(this);
		return false;
	}
	return true;
}
bool StaticMeshComponent::InitFromFile2(ID3D12GraphicsCommandList* inCmdList, const char* inFilePath) {
	ReleaseOwnedGpuResources("StaticMesh.InitFromFile2");
	ResetStaticMeshCpuData(this);
	FILE* pFile = nullptr;
	errno_t err = fopen_s(&pFile, inFilePath, "rb");
	if (err != 0 || !pFile) {
		printf("[StaticMesh] Missing asset: %s\n", inFilePath ? inFilePath : "<null>");
		return false;
	}
	int vertice_count = 0;
	if (fread(&vertice_count, 1, sizeof(int), pFile) != sizeof(int) || vertice_count <= 0) {
		fclose(pFile);
		printf("[StaticMesh] Invalid vertex count: %s\n", inFilePath ? inFilePath : "<null>");
		return false;
	}
	mVertexCount = vertice_count;
	mVertexData = new StaticMeshVertexDataEx[vertice_count];
	mVertexDataSize = sizeof(StaticMeshVertexDataEx);
	if (fread(mVertexData, 1, sizeof(StaticMeshVertexDataEx) * vertice_count, pFile) != sizeof(StaticMeshVertexDataEx) * static_cast<size_t>(vertice_count)) {
		fclose(pFile);
		ResetStaticMeshCpuData(this);
		printf("[StaticMesh] Invalid vertex data: %s\n", inFilePath ? inFilePath : "<null>");
		return false;
	}
	while (!feof(pFile)) {
		int nameLen = 0, indexCount = 0;
		if (fread(&nameLen, 1, sizeof(int), pFile) != sizeof(int)) {
			break;
		}
		if (nameLen <= 0 || nameLen >= 256) {
			fclose(pFile);
			ResetStaticMeshCpuData(this);
			printf("[StaticMesh] Invalid submesh name length: %s\n", inFilePath ? inFilePath : "<null>");
			return false;
		}
		char name[256] = { 0 };
		if (fread(name, 1, sizeof(char) * nameLen, pFile) != static_cast<size_t>(nameLen) ||
			fread(&indexCount, 1, sizeof(int), pFile) != sizeof(int) ||
			indexCount <= 0) {
			fclose(pFile);
			ResetStaticMeshCpuData(this);
			printf("[StaticMesh] Invalid submesh metadata: %s\n", inFilePath ? inFilePath : "<null>");
			return false;
		}
		D3D12SubMesh* submesh = new D3D12SubMesh;
		submesh->mIndexCount = indexCount;
		submesh->mIndexes = new unsigned int[indexCount];
		if (fread(submesh->mIndexes, 1, sizeof(unsigned int) * indexCount, pFile) != sizeof(unsigned int) * static_cast<size_t>(indexCount)) {
			delete[] submesh->mIndexes;
			delete submesh;
			fclose(pFile);
			ResetStaticMeshCpuData(this);
			printf("[StaticMesh] Invalid index data: %s\n", inFilePath ? inFilePath : "<null>");
			return false;
		}

		int indexBufferSize = sizeof(unsigned int) * submesh->mIndexCount;
		submesh->mIBO = GenBufferObject(inCmdList, submesh->mIndexes, indexBufferSize, D3D12_RESOURCE_STATE_INDEX_BUFFER);
		if (!submesh->mIBO) {
			delete[] submesh->mIndexes;
			delete submesh;
			fclose(pFile);
			ResetStaticMeshCpuData(this);
			printf("[StaticMesh] Failed to create index buffer: %s\n", inFilePath ? inFilePath : "<null>");
			return false;
		}
		submesh->mIBO->SetName(L"Index Buffer");
		submesh->mIBOView.BufferLocation = submesh->mIBO->GetGPUVirtualAddress();
		submesh->mIBOView.SizeInBytes = indexBufferSize;
		submesh->mIBOView.Format = DXGI_FORMAT_R32_UINT;
		submesh->SetGpuOwnerKind(mGpuOwnerKind);

		mSubMeshes.insert(std::pair<std::string, D3D12SubMesh*>(name, submesh));
		printf("Load StaticMesh [%s] : vertex count[%d] submesh[%s] Index[%d]\n", inFilePath, vertice_count, name, indexCount);
	}
	fclose(pFile);
	int vertexBufferSize = sizeof(StaticMeshVertexDataEx) * mVertexCount;
	mVBO = GenBufferObject(inCmdList, mVertexData, vertexBufferSize, D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER);
	if (!mVBO) {
		ResetStaticMeshCpuData(this);
		printf("[StaticMesh] Failed to create vertex buffer: %s\n", inFilePath ? inFilePath : "<null>");
		return false;
	}
	mVBO->SetName(L"Vertex Buffer");
	mVBOHandle = RegisterStaticMeshBuffer(mVBO,
		mGpuOwnerKind,
		vertexBufferSize,
		"StaticMeshVBO",
		L"Static Mesh Vertex Buffer");

	mVBOView.BufferLocation = mVBO->GetGPUVirtualAddress();
	mVBOView.StrideInBytes = sizeof(StaticMeshVertexDataEx);
	mVBOView.SizeInBytes = vertexBufferSize;
	return true;
}

bool StaticMeshComponent::InitSkyboxCube(ID3D12GraphicsCommandList* inCmdList) {
	ReleaseOwnedGpuResources("StaticMesh.InitSkyboxCube");
	ResetStaticMeshCpuData(this);
	if (!inCmdList) {
		return false;
	}

	mVertexCount = 8;
	mVertexData = new StaticMeshVertexData[mVertexCount];
	mVertexDataSize = sizeof(StaticMeshVertexData);
	SetPosition(0, -1.0f, -1.0f, -1.0f);
	SetPosition(1, 1.0f, -1.0f, -1.0f);
	SetPosition(2, 1.0f, 1.0f, -1.0f);
	SetPosition(3, -1.0f, 1.0f, -1.0f);
	SetPosition(4, -1.0f, -1.0f, 1.0f);
	SetPosition(5, 1.0f, -1.0f, 1.0f);
	SetPosition(6, 1.0f, 1.0f, 1.0f);
	SetPosition(7, -1.0f, 1.0f, 1.0f);
	for (int i = 0; i < mVertexCount; ++i) {
		const DirectX::XMFLOAT4 p = mVertexData[i].mPosition;
		SetTexcoord(i, p.x, p.y, p.z, 1.0f);
		SetNormal(i, p.x, p.y, p.z, 0.0f);
	}

	static const unsigned int kCubeIndices[] = {
		0, 2, 1, 0, 3, 2,
		4, 5, 6, 4, 6, 7,
		0, 4, 7, 0, 7, 3,
		1, 2, 6, 1, 6, 5,
		3, 7, 6, 3, 6, 2,
		0, 1, 5, 0, 5, 4
	};
	D3D12SubMesh* submesh = new D3D12SubMesh;
	submesh->mIndexCount = static_cast<int>(sizeof(kCubeIndices) / sizeof(kCubeIndices[0]));
	submesh->mIndexes = new unsigned int[submesh->mIndexCount];
	std::copy(kCubeIndices, kCubeIndices + submesh->mIndexCount, submesh->mIndexes);
	mSubMeshes.insert(std::pair<std::string, D3D12SubMesh*>("procedural_skybox_cube", submesh));

	const int vertexBufferSize = sizeof(StaticMeshVertexData) * mVertexCount;
	if (!BuildStaticMeshGpuBuffers(this, inCmdList, submesh, vertexBufferSize, "ProceduralSkyboxCubeVBO", L"Procedural Skybox Cube Vertex Buffer")) {
		ReleaseOwnedGpuResources("StaticMesh.InitSkyboxCubeFailed");
		ResetStaticMeshCpuData(this);
		return false;
	}
	return true;
}

void StaticMeshComponent::SetGpuOwnerKind(GpuResourceOwnerKind owner) {
	mGpuOwnerKind = owner;
	if (mVBO) {
		mVBOHandle = RegisterStaticMeshBuffer(mVBO,
			mGpuOwnerKind,
			mVBOView.SizeInBytes,
			"StaticMeshVBO",
			L"Static Mesh Vertex Buffer");
	}
	for (auto& subMeshPair : mSubMeshes) {
		D3D12SubMesh* subMesh = subMeshPair.second;
		if (subMesh) {
			subMesh->SetGpuOwnerKind(mGpuOwnerKind);
		}
	}
}

GpuResourceOwnerKind StaticMeshComponent::GetGpuOwnerKind() const {
	return mGpuOwnerKind;
}

GpuResourceHandle StaticMeshComponent::GetVBOHandle() const {
	return mVBOHandle;
}

void StaticMeshComponent::ReleaseOwnedGpuResources(const char* reason) {
	if (mVBO) {
		if (IsStaticMeshGpuOwnerManaged(mGpuOwnerKind)) {
			const std::string tag = MakeStaticMeshReleaseTag(reason, "VBO");
			ReleaseD3D12ObjectAfterGpuIdle(mVBO, tag.c_str());
		}
		mVBO = nullptr;
		mVBOHandle = {};
	}
	for (auto& subMeshPair : mSubMeshes) {
		D3D12SubMesh* subMesh = subMeshPair.second;
		if (subMesh) {
			subMesh->ReleaseOwnedGpuResources(reason);
		}
	}
}

void StaticMeshComponent::Render(ID3D12GraphicsCommandList* inCmdList) {
	RenderInstanced(inCmdList, 1);
}

void StaticMeshComponent::RenderInstanced(ID3D12GraphicsCommandList* inCmdList, UINT instanceCount) {
	if (!inCmdList || instanceCount == 0 || !mVBO || mVertexCount <= 0) {
		return;
	}
	D3D12_VERTEX_BUFFER_VIEW vertexBuffers[] = {
		mVBOView
	};
	inCmdList->IASetVertexBuffers(0, 1, vertexBuffers);
	if (mSubMeshes.empty()) {
		inCmdList->DrawInstanced(mVertexCount, instanceCount, 0, 0);
	}
	else {
		std::unordered_map<std::string, D3D12SubMesh*>::iterator iter = mSubMeshes.begin();
		if (iter->second->mIBO != nullptr) {
			for (; iter != mSubMeshes.end(); iter++) {
				D3D12SubMesh* submesh = iter->second;
				inCmdList->IASetIndexBuffer(&submesh->mIBOView);
				inCmdList->DrawIndexedInstanced(submesh->mIndexCount, instanceCount, 0, 0, 0);
			}
		}
	}
}
void FullScreenQuadMeshComponent::Init(ID3D12GraphicsCommandList* inCommandList) {
	mVertexCount = 4;
	mVertexData = new StaticMeshVertexData[4];
	mVertexDataSize = sizeof(StaticMeshVertexData);
	SetPosition(0, -1.0f, -1.0f, 0.0f);
	SetPosition(1, 1.0f, -1.0f, 0.0f);
	SetPosition(2, -1.0f, 1.0f, 0.0f);
	SetPosition(3, 1.0f, 1.0f, 0.0f);

	SetTexcoord(0, 0.0f, 1.0f);
	SetTexcoord(1, 1.0f, 1.0f);
	SetTexcoord(2, 0.0f, 0.0f);
	SetTexcoord(3, 1.0f, 0.0f);

	int vertexBufferSize = sizeof(StaticMeshVertexData) * mVertexCount;
	mVBO = GenBufferObject(inCommandList, mVertexData, vertexBufferSize, D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER);
	mVBO->SetName(L"FSQVertexBuffer");
	mVBOHandle = RegisterStaticMeshBuffer(mVBO,
		mGpuOwnerKind,
		vertexBufferSize,
		"FullScreenQuadVBO",
		L"Full Screen Quad Vertex Buffer");

	mVBOView.BufferLocation = mVBO->GetGPUVirtualAddress();
	mVBOView.StrideInBytes = sizeof(StaticMeshVertexData);
	mVBOView.SizeInBytes = vertexBufferSize;
}
SkinedMeshSubMesh::SkinedMeshSubMesh() {
	mVertexData = nullptr;
	mIndexes = nullptr;
	mVertexCount = 0;
	mIndexCount = 0;
	mMaterialIndex = -1;
	mSourceMeshIndex = -1;
	mPrimitiveIndex = -1;
	mLocalCenter = { 0.0f, 0.0f, 0.0f, 1.0f };
	mLocalBoundsMin = { 0.0f, 0.0f, 0.0f, 1.0f };
	mLocalBoundsMax = { 0.0f, 0.0f, 0.0f, 1.0f };
	mRenderableFlags = SkinedRenderableFlag_None;
	mVBO = nullptr;
	mIBO = nullptr;
	mVBOHandle = {};
	mIBOHandle = {};
	mGpuOwnerKind = GpuResourceOwnerKind::FeatureOwned;
	mMappedMorphVertexData = nullptr;
	mUseCpuMorphVBO = false;
	mMorphWarningLogged = false;
	mPipelineStateObject = nullptr;
	mTextureDescriptorHeap = nullptr;
	mTexture = nullptr;
	mTextureHandle = {};
	mTextureDescriptorHeapHandle = {};
	mPipelineStateHandle = {};
	mPipelineDescriptorHeapHandle = {};
}

void SkinedMeshSubMesh::SetGpuOwnerKind(GpuResourceOwnerKind owner) {
	mGpuOwnerKind = owner;
	if (mVBO) {
		mVBOHandle = RegisterSkinnedMeshBuffer(mVBO,
			mGpuOwnerKind,
			mVBOView.SizeInBytes,
			mUseCpuMorphVBO ? "SkinnedMorphCpuUploadVBO" : "SkinnedSubMeshVBO",
			mUseCpuMorphVBO ? L"Skinned Morph CPU Upload Vertex Buffer" : L"Skinned SubMesh Vertex Buffer");
	}
	if (mIBO) {
		mIBOHandle = RegisterSkinnedMeshBuffer(mIBO,
			mGpuOwnerKind,
			mIBOView.SizeInBytes,
			"SkinnedSubMeshIBO",
			L"Skinned SubMesh Index Buffer");
	}
	if (mTexture) {
		mTextureHandle = RegisterSkinnedGpuResource(mTexture,
			GpuResourceCategory::Texture,
			mGpuOwnerKind,
			0,
			"SkinnedSubMeshTexture",
			L"Skinned SubMesh Texture");
	}
	if (mTextureDescriptorHeap) {
		mTextureDescriptorHeapHandle = RegisterSkinnedDescriptorHeap(mTextureDescriptorHeap,
			mGpuOwnerKind,
			1,
			D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE,
			"SkinnedSubMeshTextureHeap",
			L"Skinned SubMesh Texture Heap");
	}
	if (mPipelineStateObject) {
		if (mPipelineStateObject->mPSO) {
			mPipelineStateHandle = RegisterSkinnedGpuResource(mPipelineStateObject->mPSO,
				GpuResourceCategory::PipelineState,
				mGpuOwnerKind,
				0,
				"SkinnedSubMeshPipelineState",
				L"Skinned SubMesh Pipeline State");
		}
		if (mPipelineStateObject->mDescriptorHeap) {
			mPipelineDescriptorHeapHandle = RegisterSkinnedDescriptorHeap(mPipelineStateObject->mDescriptorHeap,
				mGpuOwnerKind,
				0,
				D3D12_DESCRIPTOR_HEAP_FLAG_NONE,
				"SkinnedSubMeshPipelineDescriptorHeap",
				L"Skinned SubMesh Pipeline Descriptor Heap");
		}
	}
}

GpuResourceOwnerKind SkinedMeshSubMesh::GetGpuOwnerKind() const {
	return mGpuOwnerKind;
}

GpuResourceHandle SkinedMeshSubMesh::GetVBOHandle() const {
	return mVBOHandle;
}

GpuResourceHandle SkinedMeshSubMesh::GetIBOHandle() const {
	return mIBOHandle;
}

GpuResourceHandle SkinedMeshSubMesh::GetTextureHandle() const {
	return mTextureHandle;
}

GpuResourceHandle SkinedMeshSubMesh::GetTextureDescriptorHeapHandle() const {
	return mTextureDescriptorHeapHandle;
}

GpuResourceHandle SkinedMeshSubMesh::GetPipelineStateHandle() const {
	return mPipelineStateHandle;
}

GpuResourceHandle SkinedMeshSubMesh::GetPipelineDescriptorHeapHandle() const {
	return mPipelineDescriptorHeapHandle;
}

void SkinedMeshSubMesh::ReleaseOwnedGpuResources(const char* reason) {
	if (mMappedMorphVertexData && mVBO) {
		mVBO->Unmap(0, nullptr);
		mMappedMorphVertexData = nullptr;
	}
	if (mVBO) {
		if (IsSkinnedMeshGpuOwnerManaged(mGpuOwnerKind)) {
			const std::string tag = MakeSkinnedMeshReleaseTag(reason,
				mUseCpuMorphVBO ? "MorphCpuUploadVBO" : "VBO");
			ReleaseD3D12ObjectAfterGpuIdle(mVBO, tag.c_str());
		}
		mVBO = nullptr;
		mVBOHandle = {};
	}
	if (mMorphBaseVertexBuffer) {
		if (IsSkinnedMeshGpuOwnerManaged(mGpuOwnerKind)) {
			const std::string tag = MakeSkinnedMeshReleaseTag(reason, "MorphBaseVertexBuffer");
			ReleaseD3D12ObjectAfterGpuIdle(mMorphBaseVertexBuffer, tag.c_str());
		}
		mMorphBaseVertexBuffer = nullptr;
	}
	if (mMorphDeltaBuffer) {
		if (IsSkinnedMeshGpuOwnerManaged(mGpuOwnerKind)) {
			const std::string tag = MakeSkinnedMeshReleaseTag(reason, "MorphDeltaBuffer");
			ReleaseD3D12ObjectAfterGpuIdle(mMorphDeltaBuffer, tag.c_str());
		}
		mMorphDeltaBuffer = nullptr;
	}
	if (mMorphDescriptorHeap) {
		if (IsSkinnedMeshGpuOwnerManaged(mGpuOwnerKind)) {
			const std::string tag = MakeSkinnedMeshReleaseTag(reason, "MorphDescriptorHeap");
			ReleaseD3D12ObjectAfterGpuIdle(mMorphDescriptorHeap, tag.c_str());
		}
		mMorphDescriptorHeap = nullptr;
	}
	if (mIBO) {
		if (IsSkinnedMeshGpuOwnerManaged(mGpuOwnerKind)) {
			const std::string tag = MakeSkinnedMeshReleaseTag(reason, "IBO");
			ReleaseD3D12ObjectAfterGpuIdle(mIBO, tag.c_str());
		}
		mIBO = nullptr;
		mIBOHandle = {};
	}
	if (mTexture) {
		if (IsSkinnedMeshGpuOwnerManaged(mGpuOwnerKind)) {
			const std::string tag = MakeSkinnedMeshReleaseTag(reason, "Texture");
			ReleaseD3D12ObjectAfterGpuIdle(mTexture, tag.c_str());
		}
		mTexture = nullptr;
		mTextureHandle = {};
	}
	if (mTextureDescriptorHeap) {
		if (IsSkinnedMeshGpuOwnerManaged(mGpuOwnerKind)) {
			const std::string tag = MakeSkinnedMeshReleaseTag(reason, "TextureHeap");
			ReleaseD3D12ObjectAfterGpuIdle(mTextureDescriptorHeap, tag.c_str());
		}
		mTextureDescriptorHeap = nullptr;
		mTextureDescriptorHeapHandle = {};
	}
	if (mPipelineStateObject) {
		if (mPipelineStateObject->mPSO) {
			if (IsSkinnedMeshGpuOwnerManaged(mGpuOwnerKind)) {
				const std::string tag = MakeSkinnedMeshReleaseTag(reason, "PipelineState");
				ReleaseD3D12ObjectAfterGpuIdle(mPipelineStateObject->mPSO, tag.c_str());
			}
			mPipelineStateObject->mPSO = nullptr;
			mPipelineStateHandle = {};
		}
		if (mPipelineStateObject->mDescriptorHeap) {
			if (IsSkinnedMeshGpuOwnerManaged(mGpuOwnerKind)) {
				const std::string tag = MakeSkinnedMeshReleaseTag(reason, "PipelineDescriptorHeap");
				ReleaseD3D12ObjectAfterGpuIdle(mPipelineStateObject->mDescriptorHeap, tag.c_str());
			}
			mPipelineStateObject->mDescriptorHeap = nullptr;
			mPipelineDescriptorHeapHandle = {};
		}
	}
}

static ID3D12Resource* CreateCpuWritableVertexBuffer(const void* data, size_t dataSize, void** outMappedData) {
	if (outMappedData) {
		*outMappedData = nullptr;
	}
	if (dataSize == 0) {
		return nullptr;
	}

	D3D12_HEAP_PROPERTIES heapProperties = {};
	heapProperties.Type = D3D12_HEAP_TYPE_UPLOAD;
	heapProperties.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_UNKNOWN;
	heapProperties.MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN;
	heapProperties.CreationNodeMask = 1;
	heapProperties.VisibleNodeMask = 1;

	D3D12_RESOURCE_DESC resourceDesc = {};
	resourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
	resourceDesc.Alignment = 0;
	resourceDesc.Width = static_cast<UINT64>(dataSize);
	resourceDesc.Height = 1;
	resourceDesc.DepthOrArraySize = 1;
	resourceDesc.MipLevels = 1;
	resourceDesc.Format = DXGI_FORMAT_UNKNOWN;
	resourceDesc.SampleDesc.Count = 1;
	resourceDesc.SampleDesc.Quality = 0;
	resourceDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
	resourceDesc.Flags = D3D12_RESOURCE_FLAG_NONE;

	ID3D12Resource* buffer = nullptr;
	HRESULT hr = GetDirect3DDevice()->CreateCommittedResource(
		&heapProperties,
		D3D12_HEAP_FLAG_NONE,
		&resourceDesc,
		D3D12_RESOURCE_STATE_GENERIC_READ,
		nullptr,
		IID_PPV_ARGS(&buffer));
	if (FAILED(hr) || !buffer) {
		return nullptr;
	}

	void* mapped = nullptr;
	D3D12_RANGE readRange = { 0, 0 };
	hr = buffer->Map(0, &readRange, &mapped);
	if (FAILED(hr) || !mapped) {
		// Release category: pre-submit failure. This CPU-writable VBO has not
		// been bound or submitted when mapping fails during creation.
		buffer->Release();
		return nullptr;
	}
	if (data) {
		memcpy(mapped, data, dataSize);
	}
	if (outMappedData) {
		*outMappedData = mapped;
	}
	RegisterGpuResource(buffer,
		GpuResourceCategory::Buffer,
		GpuResourceOwnerKind::FeatureOwned,
		static_cast<UINT64>(dataSize),
		"Buffer.CpuWritableVertexBuffer",
		L"CPU Writable Vertex Buffer");
	return buffer;
}

static constexpr UINT kGpuMorphMaxTargets = 64;

struct GpuMorphDeltaData {
	DirectX::XMFLOAT4 positionDelta;
	DirectX::XMFLOAT4 normalDelta;
};

struct GpuMorphComputeConstants {
	UINT vertexCount = 0;
	UINT targetCount = 0;
	UINT reserved0 = 0;
	UINT reserved1 = 0;
	// The consumer shader declares a scalar cbuffer array. Each element has 16-byte stride.
	DirectX::XMFLOAT4 weights[kGpuMorphMaxTargets] = {};
};
static_assert(sizeof(GpuMorphComputeConstants) == 16 * (kGpuMorphMaxTargets + 1),
	"Consumer morph constants must match the HLSL scalar-array layout.");

static ID3D12RootSignature* gGltfMorphComputeRootSignature = nullptr;
static ID3D12PipelineState* gGltfMorphComputePipelineState = nullptr;

static ID3D12Resource* CreateDefaultBufferWithFlags(
	ID3D12GraphicsCommandList* cmd,
	const void* data,
	size_t dataSize,
	D3D12_RESOURCE_FLAGS flags,
	D3D12_RESOURCE_STATES finalState,
	const char* tag,
	const wchar_t* debugName) {
	if (!cmd || !data || dataSize == 0 || dataSize > static_cast<size_t>(UINT_MAX)) {
		return nullptr;
	}
	ID3D12Device* device = GetDirect3DDevice();
	if (!device) {
		return nullptr;
	}
	const UINT64 bufferSize = static_cast<UINT64>(dataSize);
	D3D12_RESOURCE_DESC bufferDesc = {};
	bufferDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
	bufferDesc.Width = bufferSize;
	bufferDesc.Height = 1;
	bufferDesc.DepthOrArraySize = 1;
	bufferDesc.MipLevels = 1;
	bufferDesc.Format = DXGI_FORMAT_UNKNOWN;
	bufferDesc.SampleDesc.Count = 1;
	bufferDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
	bufferDesc.Flags = flags;

	ID3D12Resource* defaultBuffer = nullptr;
	D3D12_HEAP_PROPERTIES defaultHeap = InitD3D12HeapProperties(D3D12_HEAP_TYPE_DEFAULT);
	HRESULT hr = device->CreateCommittedResource(
		&defaultHeap,
		D3D12_HEAP_FLAG_NONE,
		&bufferDesc,
		D3D12_RESOURCE_STATE_COPY_DEST,
		nullptr,
		IID_PPV_ARGS(&defaultBuffer));
	if (FAILED(hr) || !defaultBuffer) {
		printf("[GLTFMorphCompute] Output buffer create failed hr=0x%08X bytes=%llu\n",
			static_cast<unsigned>(hr),static_cast<unsigned long long>(bufferSize));
		return nullptr;
	}
	if (debugName) {
		defaultBuffer->SetName(debugName);
	}

	ID3D12Resource* uploadBuffer = nullptr;
	D3D12_HEAP_PROPERTIES uploadHeap = InitD3D12HeapProperties(D3D12_HEAP_TYPE_UPLOAD);
	// The upload buffer only supplies the initial CopyBufferRegion source.
	// It cannot inherit ALLOW_UNORDERED_ACCESS from the GPU output buffer.
	D3D12_RESOURCE_DESC uploadDesc = bufferDesc;
	uploadDesc.Flags = D3D12_RESOURCE_FLAG_NONE;
	hr = device->CreateCommittedResource(
		&uploadHeap,
		D3D12_HEAP_FLAG_NONE,
		&uploadDesc,
		D3D12_RESOURCE_STATE_GENERIC_READ,
		nullptr,
		IID_PPV_ARGS(&uploadBuffer));
	if (FAILED(hr) || !uploadBuffer) {
		printf("[GLTFMorphCompute] Upload buffer create failed hr=0x%08X bytes=%llu\n",
			static_cast<unsigned>(hr),static_cast<unsigned long long>(bufferSize));
		defaultBuffer->Release();
		return nullptr;
	}
	uploadBuffer->SetName(L"GLTF Morph Upload Buffer");

	void* mapped = nullptr;
	hr = uploadBuffer->Map(0, nullptr, &mapped);
	if (FAILED(hr) || !mapped) {
		uploadBuffer->Release();
		defaultBuffer->Release();
		return nullptr;
	}
	memcpy(mapped, data, dataSize);
	uploadBuffer->Unmap(0, nullptr);

	cmd->CopyBufferRegion(defaultBuffer, 0, uploadBuffer, 0, bufferSize);
	D3D12_RESOURCE_BARRIER barrier = InitResourceBarrier(defaultBuffer, D3D12_RESOURCE_STATE_COPY_DEST, finalState);
	cmd->ResourceBarrier(1, &barrier);

	RegisterGpuResource(defaultBuffer,
		GpuResourceCategory::Buffer,
		GpuResourceOwnerKind::FeatureOwned,
		bufferSize,
		tag ? tag : "Buffer.CreateDefaultBufferWithFlags",
		debugName ? debugName : L"Default Buffer");
	RegisterGpuResource(uploadBuffer,
		GpuResourceCategory::UploadBuffer,
		GpuResourceOwnerKind::Temporary,
		bufferSize,
		"UploadTempBuffer.CreateDefaultBufferWithFlags",
		L"GLTF Morph Upload Buffer");
	UploadManager::RetireUploadResource(uploadBuffer, bufferSize, "UploadTempBuffer.CreateDefaultBufferWithFlags");
	return defaultBuffer;
}

static ID3D12RootSignature* CreateGltfMorphComputeRootSignature() {
	ID3D12Device* device = GetDirect3DDevice();
	if (!device) {
		return nullptr;
	}
	D3D12_DESCRIPTOR_RANGE srvRanges[1] = {};
	srvRanges[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
	srvRanges[0].NumDescriptors = 2;
	srvRanges[0].BaseShaderRegister = 0;
	srvRanges[0].RegisterSpace = 0;
	srvRanges[0].OffsetInDescriptorsFromTableStart = 0;

	D3D12_DESCRIPTOR_RANGE uavRanges[1] = {};
	uavRanges[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
	uavRanges[0].NumDescriptors = 1;
	uavRanges[0].BaseShaderRegister = 0;
	uavRanges[0].RegisterSpace = 0;
	uavRanges[0].OffsetInDescriptorsFromTableStart = 0;

	D3D12_ROOT_DESCRIPTOR cbv = {};
	cbv.ShaderRegister = 0;
	cbv.RegisterSpace = 0;

	D3D12_ROOT_PARAMETER rootParameters[3] = {};
	rootParameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
	rootParameters[0].Descriptor = cbv;
	rootParameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
	rootParameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
	rootParameters[1].DescriptorTable.NumDescriptorRanges = _countof(srvRanges);
	rootParameters[1].DescriptorTable.pDescriptorRanges = srvRanges;
	rootParameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
	rootParameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
	rootParameters[2].DescriptorTable.NumDescriptorRanges = _countof(uavRanges);
	rootParameters[2].DescriptorTable.pDescriptorRanges = uavRanges;
	rootParameters[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

	D3D12_ROOT_SIGNATURE_DESC desc = {};
	desc.NumParameters = _countof(rootParameters);
	desc.pParameters = rootParameters;
	desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_NONE;

	ID3DBlob* signature = nullptr;
	ID3DBlob* error = nullptr;
	HRESULT hr = D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &signature, &error);
	if (FAILED(hr)) {
		if (error) {
			printf("[GLTFMorphCompute] Root signature serialize failed: %s\n", static_cast<const char*>(error->GetBufferPointer()));
			error->Release();
		}
		return nullptr;
	}
	if (error) {
		error->Release();
	}
	ID3D12RootSignature* rootSignature = nullptr;
	hr = device->CreateRootSignature(0, signature->GetBufferPointer(), signature->GetBufferSize(), IID_PPV_ARGS(&rootSignature));
	signature->Release();
	if (FAILED(hr) || !rootSignature) {
		printf("[GLTFMorphCompute] Root signature create failed hr=0x%08X\n", static_cast<unsigned int>(hr));
		return nullptr;
	}
	RegisterGpuResource(rootSignature,
		GpuResourceCategory::GlobalObject,
		GpuResourceOwnerKind::FeatureOwned,
		0,
		"GLTFMorphCompute.RootSignature",
		L"GLTF Morph Compute Root Signature");
	return rootSignature;
}

static bool EnsureGltfMorphComputePipeline() {
	if (gGltfMorphComputeRootSignature && gGltfMorphComputePipelineState) {
		return true;
	}
	if (!gGltfMorphComputeRootSignature) {
		gGltfMorphComputeRootSignature = CreateGltfMorphComputeRootSignature();
	}
	if (!gGltfMorphComputeRootSignature) {
		return false;
	}
	if (!gGltfMorphComputePipelineState) {
		GPUProgram* program = GPUProgram::GetComputeProgram(L"Res/gltf_morph_cs.hlsl");
		if (!program) {
			return false;
		}
		gGltfMorphComputePipelineState = GenComputePipelineStateObject(gGltfMorphComputeRootSignature, program);
	}
	return gGltfMorphComputePipelineState != nullptr;
}

void ShutdownSkinnedMeshComputeResources() {
	DeferredReleaseAndNull(gGltfMorphComputePipelineState, "GLTFMorphCompute.PSO");
	DeferredReleaseAndNull(gGltfMorphComputeRootSignature, "GLTFMorphCompute.RootSignature");
}

static void WriteStructuredBufferSrv(
	ID3D12Resource* resource,
	UINT elementCount,
	UINT stride,
	D3D12_CPU_DESCRIPTOR_HANDLE handle) {
	D3D12_SHADER_RESOURCE_VIEW_DESC desc = {};
	desc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
	desc.Format = DXGI_FORMAT_UNKNOWN;
	desc.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
	desc.Buffer.FirstElement = 0;
	desc.Buffer.NumElements = elementCount;
	desc.Buffer.StructureByteStride = stride;
	desc.Buffer.Flags = D3D12_BUFFER_SRV_FLAG_NONE;
	GetDirect3DDevice()->CreateShaderResourceView(resource, &desc, handle);
}

static void WriteStructuredBufferUav(
	ID3D12Resource* resource,
	UINT elementCount,
	UINT stride,
	D3D12_CPU_DESCRIPTOR_HANDLE handle) {
	D3D12_UNORDERED_ACCESS_VIEW_DESC desc = {};
	desc.Format = DXGI_FORMAT_UNKNOWN;
	desc.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
	desc.Buffer.FirstElement = 0;
	desc.Buffer.NumElements = elementCount;
	desc.Buffer.StructureByteStride = stride;
	desc.Buffer.CounterOffsetInBytes = 0;
	desc.Buffer.Flags = D3D12_BUFFER_UAV_FLAG_NONE;
	GetDirect3DDevice()->CreateUnorderedAccessView(resource, nullptr, &desc, handle);
}

static bool InitializeGpuMorphResources(ID3D12GraphicsCommandList* cmd, SkinedMeshSubMesh& mesh) {
	if (!cmd ||
		mesh.mVertexCount <= 0 ||
		mesh.mMorphTargets.empty() ||
		mesh.mBaseMorphVertexData.empty() ||
		mesh.mMorphTargets.size() > kGpuMorphMaxTargets ||
		!EnsureGltfMorphComputePipeline()) {
		return false;
	}
	const size_t vertexCount = static_cast<size_t>(mesh.mVertexCount);
	std::vector<GpuMorphDeltaData> deltas;
	deltas.resize(vertexCount * mesh.mMorphTargets.size());
	for (size_t targetIndex = 0; targetIndex < mesh.mMorphTargets.size(); ++targetIndex) {
		const CgltfMorphTargetData& target = mesh.mMorphTargets[targetIndex];
		for (size_t vertexIndex = 0; vertexIndex < vertexCount; ++vertexIndex) {
			GpuMorphDeltaData& delta = deltas[targetIndex * vertexCount + vertexIndex];
			delta.positionDelta = target.positionDeltas.size() == vertexCount
				? target.positionDeltas[vertexIndex]
				: DirectX::XMFLOAT4{ 0.0f, 0.0f, 0.0f, 0.0f };
			delta.normalDelta = target.normalDeltas.size() == vertexCount
				? target.normalDeltas[vertexIndex]
				: DirectX::XMFLOAT4{ 0.0f, 0.0f, 0.0f, 0.0f };
		}
	}

	mesh.mMorphBaseVertexBuffer = GenBufferObject(
		cmd,
		mesh.mBaseMorphVertexData.data(),
		static_cast<int>(mesh.mBaseMorphVertexData.size() * sizeof(SkinedMeshVertexData)),
		D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER);
	mesh.mMorphDeltaBuffer = GenBufferObject(
		cmd,
		deltas.data(),
		static_cast<int>(deltas.size() * sizeof(GpuMorphDeltaData)),
		D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
	mesh.mVBO = CreateDefaultBufferWithFlags(
		cmd,
		mesh.mBaseMorphVertexData.data(),
		mesh.mBaseMorphVertexData.size() * sizeof(SkinedMeshVertexData),
		D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
		D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER,
		"GLTFMorphCompute.OutputVBO",
		L"GLTF Morph Compute Output Vertex Buffer");
	mesh.mMorphOutputState = D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER;
	mesh.mMorphDescriptorHeap = CreateDescriptorHeap(
		3,
		D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,
		GpuResourceOwnerKind::FeatureOwned,
		"GLTFMorphCompute.DescriptorHeap",
		L"GLTF Morph Compute Descriptor Heap");
	if (!mesh.mMorphBaseVertexBuffer || !mesh.mMorphDeltaBuffer || !mesh.mVBO || !mesh.mMorphDescriptorHeap) {
		if (mesh.mMorphBaseVertexBuffer) {
			ReleaseD3D12ObjectAfterGpuIdle(mesh.mMorphBaseVertexBuffer, "GLTFMorphCompute.InitFailure.BaseVertexBuffer");
			mesh.mMorphBaseVertexBuffer = nullptr;
		}
		if (mesh.mMorphDeltaBuffer) {
			ReleaseD3D12ObjectAfterGpuIdle(mesh.mMorphDeltaBuffer, "GLTFMorphCompute.InitFailure.DeltaBuffer");
			mesh.mMorphDeltaBuffer = nullptr;
		}
		if (mesh.mMorphDescriptorHeap) {
			ReleaseD3D12ObjectAfterGpuIdle(mesh.mMorphDescriptorHeap, "GLTFMorphCompute.InitFailure.DescriptorHeap");
			mesh.mMorphDescriptorHeap = nullptr;
		}
		if (mesh.mVBO) {
			ReleaseD3D12ObjectAfterGpuIdle(mesh.mVBO, "GLTFMorphCompute.InitFailure.OutputVBO");
			mesh.mVBO = nullptr;
		}
		return false;
	}
	const UINT stride = GetDirect3DDevice()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
	D3D12_CPU_DESCRIPTOR_HANDLE handle = mesh.mMorphDescriptorHeap->GetCPUDescriptorHandleForHeapStart();
	WriteStructuredBufferSrv(mesh.mMorphBaseVertexBuffer, static_cast<UINT>(vertexCount), sizeof(SkinedMeshVertexData), handle);
	handle.ptr += stride;
	WriteStructuredBufferSrv(mesh.mMorphDeltaBuffer, static_cast<UINT>(deltas.size()), sizeof(GpuMorphDeltaData), handle);
	handle.ptr += stride;
	WriteStructuredBufferUav(mesh.mVBO, static_cast<UINT>(vertexCount), sizeof(SkinedMeshVertexData), handle);
	mesh.mUseGpuMorphCompute = true;
	return true;
}

static DirectX::XMFLOAT3 ToFloat3(const DirectX::XMFLOAT4& value) {
	return { value.x, value.y, value.z };
}

static float Dot3(const DirectX::XMFLOAT3& a, const DirectX::XMFLOAT3& b) {
	return a.x * b.x + a.y * b.y + a.z * b.z;
}

static float LengthSq3(const DirectX::XMFLOAT3& value) {
	return Dot3(value, value);
}

static DirectX::XMFLOAT3 NormalizeOrFallback3(const DirectX::XMFLOAT3& value, const DirectX::XMFLOAT3& fallback) {
	const float lenSq = LengthSq3(value);
	if (lenSq <= 0.00000001f) {
		return fallback;
	}
	const float invLen = 1.0f / std::sqrt(lenSq);
	return { value.x * invLen, value.y * invLen, value.z * invLen };
}

bool SkinedMeshSubMesh::HasMorphTargets() const {
	return HasCpuMorphTargets() || HasGpuMorphTargets();
}

bool SkinedMeshSubMesh::HasCpuMorphTargets() const {
	return mUseCpuMorphVBO && !mMorphTargets.empty() && !mBaseMorphVertexData.empty() && mMappedMorphVertexData != nullptr;
}

bool SkinedMeshSubMesh::HasGpuMorphTargets() const {
	return mUseGpuMorphCompute &&
		!mMorphTargets.empty() &&
		!mBaseMorphVertexData.empty() &&
		mMorphBaseVertexBuffer &&
		mMorphDeltaBuffer &&
		mMorphDescriptorHeap &&
		mVBO;
}

bool SkinedMeshSubMesh::ApplyMorphWeights(const std::vector<float>* weightsOverride) {
	if (!HasCpuMorphTargets()) {
		return false;
	}

	const std::vector<float>* activeWeights = weightsOverride && !weightsOverride->empty()
		? weightsOverride
		: &mDefaultMorphWeights;
	const size_t targetCount = mMorphTargets.size();
	if (targetCount == 0 || mBaseMorphVertexData.size() != static_cast<size_t>(mVertexCount)) {
		return false;
	}

	mScratchMorphWeights.assign(targetCount, 0.0f);
	for (size_t targetIndex = 0; targetIndex < targetCount; ++targetIndex) {
		if (activeWeights && targetIndex < activeWeights->size()) {
			mScratchMorphWeights[targetIndex] = (*activeWeights)[targetIndex];
		}
		else if (targetIndex < mDefaultMorphWeights.size()) {
			mScratchMorphWeights[targetIndex] = mDefaultMorphWeights[targetIndex];
		}
	}

	if (mLastMorphWeights.size() == mScratchMorphWeights.size()) {
		float maxDiff = 0.0f;
		for (size_t i = 0; i < mScratchMorphWeights.size(); ++i) {
			maxDiff = (std::max)(maxDiff, std::fabs(mScratchMorphWeights[i] - mLastMorphWeights[i]));
		}
		if (maxDiff < 0.0001f) {
			return true;
		}
	}
	mLastMorphWeights = mScratchMorphWeights;

	static const bool sUseActiveMorphTargetOpt = GetEnvironmentFlag(L"DX12_MORPH_ACTIVE_TARGET_OPT", true);
	mActiveMorphTargetIndices.clear();
	mActiveMorphTargetIndices.reserve(targetCount);
	for (size_t targetIndex = 0; targetIndex < targetCount; ++targetIndex) {
		if (!sUseActiveMorphTargetOpt || std::fabs(mScratchMorphWeights[targetIndex]) > 0.000001f) {
			mActiveMorphTargetIndices.push_back(targetIndex);
		}
	}

	DirectX::XMFLOAT3 centerSum = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 boundsMin = { FLT_MAX, FLT_MAX, FLT_MAX };
	DirectX::XMFLOAT3 boundsMax = { -FLT_MAX, -FLT_MAX, -FLT_MAX };
	for (int vi = 0; vi < mVertexCount; ++vi) {
		SkinedMeshVertexData vertex = mBaseMorphVertexData[vi];
		DirectX::XMFLOAT3 position = ToFloat3(vertex.mPosition);
		DirectX::XMFLOAT3 normal = ToFloat3(vertex.mNormal);
		const DirectX::XMFLOAT3 baseNormal = NormalizeOrFallback3(normal, { 0.0f, 1.0f, 0.0f });

		for (size_t activeTargetIndex = 0; activeTargetIndex < mActiveMorphTargetIndices.size(); ++activeTargetIndex) {
			const size_t targetIndex = mActiveMorphTargetIndices[activeTargetIndex];
			const float weight = mScratchMorphWeights[targetIndex];
			if (std::fabs(weight) <= 0.000001f) {
				continue;
			}
			const CgltfMorphTargetData& target = mMorphTargets[targetIndex];
			if (target.positionDeltas.size() == static_cast<size_t>(mVertexCount)) {
				const DirectX::XMFLOAT4& delta = target.positionDeltas[vi];
				position.x += delta.x * weight;
				position.y += delta.y * weight;
				position.z += delta.z * weight;
			}
			if (target.normalDeltas.size() == static_cast<size_t>(mVertexCount)) {
				const DirectX::XMFLOAT4& delta = target.normalDeltas[vi];
				normal.x += delta.x * weight;
				normal.y += delta.y * weight;
				normal.z += delta.z * weight;
			}
		}

		normal = NormalizeOrFallback3(normal, baseNormal);
		DirectX::XMFLOAT3 tangent = ToFloat3(vertex.mTangent);
		tangent.x -= normal.x * Dot3(normal, tangent);
		tangent.y -= normal.y * Dot3(normal, tangent);
		tangent.z -= normal.z * Dot3(normal, tangent);
		tangent = NormalizeOrFallback3(tangent, ToFloat3(vertex.mTangent));

		vertex.mPosition = { position.x, position.y, position.z, 1.0f };
		vertex.mNormal = { normal.x, normal.y, normal.z, 0.0f };
		vertex.mTangent = { tangent.x, tangent.y, tangent.z, vertex.mTangent.w };
		mVertexData[vi] = vertex;
		centerSum.x += position.x;
		centerSum.y += position.y;
		centerSum.z += position.z;
		boundsMin.x = (std::min)(boundsMin.x, position.x);
		boundsMin.y = (std::min)(boundsMin.y, position.y);
		boundsMin.z = (std::min)(boundsMin.z, position.z);
		boundsMax.x = (std::max)(boundsMax.x, position.x);
		boundsMax.y = (std::max)(boundsMax.y, position.y);
		boundsMax.z = (std::max)(boundsMax.z, position.z);
	}
	const float invVertexCount = mVertexCount > 0 ? (1.0f / static_cast<float>(mVertexCount)) : 0.0f;
	mLocalCenter = {
		centerSum.x * invVertexCount,
		centerSum.y * invVertexCount,
		centerSum.z * invVertexCount,
		1.0f
	};
	if (mVertexCount > 0) {
		mLocalBoundsMin = { boundsMin.x, boundsMin.y, boundsMin.z, 1.0f };
		mLocalBoundsMax = { boundsMax.x, boundsMax.y, boundsMax.z, 1.0f };
	}

	return true;
}

bool SkinedMeshSubMesh::ApplyMorphWeightsGpu(ID3D12GraphicsCommandList* cmd, const std::vector<float>* weightsOverride) {
	mLastGpuMorphDispatched = false;
	if (!cmd || !HasGpuMorphTargets() || !EnsureGltfMorphComputePipeline()) {
		return false;
	}
	const std::vector<float>* activeWeights = weightsOverride && !weightsOverride->empty()
		? weightsOverride
		: &mDefaultMorphWeights;
	const size_t targetCount = mMorphTargets.size();
	if (targetCount == 0 || targetCount > kGpuMorphMaxTargets || mBaseMorphVertexData.size() != static_cast<size_t>(mVertexCount)) {
		return false;
	}

	mScratchMorphWeights.assign(targetCount, 0.0f);
	for (size_t targetIndex = 0; targetIndex < targetCount; ++targetIndex) {
		if (activeWeights && targetIndex < activeWeights->size()) {
			mScratchMorphWeights[targetIndex] = (*activeWeights)[targetIndex];
		}
		else if (targetIndex < mDefaultMorphWeights.size()) {
			mScratchMorphWeights[targetIndex] = mDefaultMorphWeights[targetIndex];
		}
	}

	if (mLastMorphWeights.size() == mScratchMorphWeights.size()) {
		float maxDiff = 0.0f;
		bool changesShaderActiveSet = false;
		for (size_t i = 0; i < mScratchMorphWeights.size(); ++i) {
			maxDiff = (std::max)(maxDiff, std::fabs(mScratchMorphWeights[i] - mLastMorphWeights[i]));
			// Match the shader's inactive interval. A tiny final stored value
			// must not keep the previous corrective VBO through a neutral pose.
			constexpr float kShaderWeightEpsilon = 0.000001f;
			changesShaderActiveSet |= (std::fabs(mScratchMorphWeights[i]) > kShaderWeightEpsilon) !=
				(std::fabs(mLastMorphWeights[i]) > kShaderWeightEpsilon);
		}
		if (maxDiff < 0.0001f && !changesShaderActiveSet) {
			return true;
		}
	}
	mLastMorphWeights = mScratchMorphWeights;

	GpuMorphComputeConstants constants = {};
	constants.vertexCount = static_cast<UINT>(mVertexCount);
	constants.targetCount = static_cast<UINT>(targetCount);
	for (size_t i = 0; i < targetCount && i < kGpuMorphMaxTargets; ++i) {
		constants.weights[i].x = mScratchMorphWeights[i];
	}
	// A dispatch records an address, not the current upload bytes. Allocate an
	// immutable, 256-byte-aligned snapshot for every distinct dispatch; retire
	// only after the submission fence (never overwrite a shared CB pre-submit).
	const auto dispatchConstants = UploadManager::UploadTransientConstants(&constants, sizeof(constants));
	if (!dispatchConstants) {
		mLastMorphWeights.clear();
		return false;
	}

	if (mMorphOutputState != D3D12_RESOURCE_STATE_UNORDERED_ACCESS) {
		D3D12_RESOURCE_BARRIER barrier = InitResourceBarrier(mVBO, mMorphOutputState, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
		cmd->ResourceBarrier(1, &barrier);
		mMorphOutputState = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
	}

	cmd->SetComputeRootSignature(gGltfMorphComputeRootSignature);
	cmd->SetPipelineState(gGltfMorphComputePipelineState);
	ID3D12DescriptorHeap* heaps[] = { mMorphDescriptorHeap };
	cmd->SetDescriptorHeaps(_countof(heaps), heaps);
	cmd->SetComputeRootConstantBufferView(0, dispatchConstants);
	const UINT stride = GetDirect3DDevice()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
	D3D12_GPU_DESCRIPTOR_HANDLE srvTable = mMorphDescriptorHeap->GetGPUDescriptorHandleForHeapStart();
	D3D12_GPU_DESCRIPTOR_HANDLE uavTable = srvTable;
	uavTable.ptr += static_cast<UINT64>(2u) * stride;
	cmd->SetComputeRootDescriptorTable(1, srvTable);
	cmd->SetComputeRootDescriptorTable(2, uavTable);
	cmd->Dispatch((static_cast<UINT>(mVertexCount) + 127u) / 128u, 1u, 1u);
	mLastGpuMorphDispatched = true;

	D3D12_RESOURCE_BARRIER uavBarrier = {};
	uavBarrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
	uavBarrier.UAV.pResource = mVBO;
	cmd->ResourceBarrier(1, &uavBarrier);

	D3D12_RESOURCE_BARRIER toVertex = InitResourceBarrier(mVBO, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER);
	cmd->ResourceBarrier(1, &toVertex);
	mMorphOutputState = D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER;
	return true;
}
ID3D12RootSignature* gSkinedMeshRootSignature = nullptr;
static ID3D12RootSignature* InitializeSkinedMeshRootSignature() {
	D3D12_DESCRIPTOR_RANGE  cbDescriptorRanges[1]; // only one range right now
	cbDescriptorRanges[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_CBV; // this is a range of constant buffer views (descriptors)
	cbDescriptorRanges[0].NumDescriptors = 1; // we only have one constant buffer, so the range is only 1
	cbDescriptorRanges[0].BaseShaderRegister = 0; // start index of the shader registers in the range
	cbDescriptorRanges[0].RegisterSpace = 0; // space 0. can usually be zero
	cbDescriptorRanges[0].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND; // this appends the range to the end of the root signature descriptor tables

	D3D12_DESCRIPTOR_RANGE  srvDescriptorRanges[1]; // only one range right now
	srvDescriptorRanges[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV; // this is a range of shader resource views (descriptors)
	srvDescriptorRanges[0].NumDescriptors = 1; // we only have one texture right now, so the range is only 1
	srvDescriptorRanges[0].BaseShaderRegister = 0; // start index of the shader registers in the range
	srvDescriptorRanges[0].RegisterSpace = 0; // space 0. can usually be zero
	srvDescriptorRanges[0].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND; // this appends the range to the end of the root signature descriptor tables

	D3D12_ROOT_DESCRIPTOR rootCBVDescriptor;
	rootCBVDescriptor.RegisterSpace = 0;
	rootCBVDescriptor.ShaderRegister = 0;

	D3D12_ROOT_DESCRIPTOR_TABLE cbDescriptorTable;
	cbDescriptorTable.NumDescriptorRanges = _countof(cbDescriptorRanges); // we only have one range
	cbDescriptorTable.pDescriptorRanges = &cbDescriptorRanges[0]; // the pointer to the beginning of our ranges array

	D3D12_ROOT_DESCRIPTOR_TABLE srvDescriptorTable;
	srvDescriptorTable.NumDescriptorRanges = _countof(srvDescriptorRanges); // we only have one range
	srvDescriptorTable.pDescriptorRanges = &srvDescriptorRanges[0]; // the pointer to the beginning of our ranges array

	D3D12_ROOT_PARAMETER  rootParameters[2];

	rootParameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
	rootParameters[0].Descriptor = rootCBVDescriptor;
	rootParameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;

	rootParameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
	rootParameters[1].DescriptorTable = srvDescriptorTable;
	rootParameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;


	D3D12_STATIC_SAMPLER_DESC sampler = {};
	sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_POINT;
	sampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_BORDER;
	sampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_BORDER;
	sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_BORDER;
	sampler.MipLODBias = 0;
	sampler.MaxAnisotropy = 0;
	sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
	sampler.BorderColor = D3D12_STATIC_BORDER_COLOR_TRANSPARENT_BLACK;
	sampler.MinLOD = 0.0f;
	sampler.MaxLOD = D3D12_FLOAT32_MAX;
	sampler.ShaderRegister = 0;
	sampler.RegisterSpace = 0;
	sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;


	D3D12_ROOT_SIGNATURE_DESC rootSignatureDesc;
	rootSignatureDesc.NumParameters = _countof(rootParameters);
	rootSignatureDesc.pParameters = rootParameters;
	rootSignatureDesc.NumStaticSamplers = 1;
	rootSignatureDesc.pStaticSamplers = &sampler;
	rootSignatureDesc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT |
		D3D12_ROOT_SIGNATURE_FLAG_DENY_HULL_SHADER_ROOT_ACCESS |
		D3D12_ROOT_SIGNATURE_FLAG_DENY_DOMAIN_SHADER_ROOT_ACCESS |
		D3D12_ROOT_SIGNATURE_FLAG_DENY_GEOMETRY_SHADER_ROOT_ACCESS;

	ID3DBlob* signature;
	HRESULT hr = D3D12SerializeRootSignature(&rootSignatureDesc, D3D_ROOT_SIGNATURE_VERSION_1, &signature, nullptr);
	if (FAILED(hr))
	{
		return nullptr;
	}
	ID3D12RootSignature* d3d12RootSignature;
	hr = GetDirect3DDevice()->CreateRootSignature(0, signature->GetBufferPointer(), signature->GetBufferSize(), IID_PPV_ARGS(&d3d12RootSignature));
	if (FAILED(hr))
	{
		return nullptr;
	}
	gSkinedMeshRootSignature = d3d12RootSignature;
	return d3d12RootSignature;
}
void GenSkinedMeshPipelineStateObject(PipelineStateObject* inPipelineStateObject) {
	GPUProgram* prog = GPUProgram::GetGPUProgram(L"Res/pbr_1_vs.hlsl", L"Res/pbr_1_ps.hlsl");
	if (!prog) {
		printf("[PSO] shader failed\n");
		return;
	}

	inPipelineStateObject->mPSO = GenPipelineStateObject2(
		Material::mRootSignature,
		prog,
		D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE,
		true,
		true,
		DXGI_FORMAT_R32G32B32A32_FLOAT,
		D3D12_CULL_MODE_BACK,
		false);
}


void SkinedMeshComponent::InitFromFile(ID3D12GraphicsCommandList* inCmdList,const char* inFilePath) {
	FILE* pFile = nullptr;
	errno_t err = fopen_s(&pFile, inFilePath, "rb");
	if (err == 0) {
		fread(&mFrameRate, 1, sizeof(int), pFile);
		fread(&mFrameCount, 1, sizeof(int), pFile);
		fread(&mBoneCount, 1, sizeof(int), pFile);
		fread(&mMeshCount, 1, sizeof(int), pFile);
		for (int meshIndex = 0; meshIndex < mMeshCount; ++meshIndex) {
			SkinedMeshSubMesh* mesh = new SkinedMeshSubMesh;
			mesh->mPipelineStateObject = new PipelineStateObject;
			//mesh->mPipelineStateObject->mRootSignature = InitializeSkinedMeshRootSignature();

			fread(&mesh->mVertexCount, sizeof(int), 1, pFile);
			mesh->mVertexData = new SkinedMeshVertexData[mesh->mVertexCount];
			fread(mesh->mVertexData, sizeof(SkinedMeshVertexData), mesh->mVertexCount, pFile);
			fread(&mesh->mIndexCount, sizeof(int), 1, pFile);
			mesh->mIndexes = new unsigned int[mesh->mIndexCount];
			fread(mesh->mIndexes, 1, sizeof(unsigned int) * mesh->mIndexCount, pFile);

			DXGI_FORMAT dxformat = DXGI_FORMAT_UNKNOWN;
			mesh->mTexture = CreateTexture2D(inCmdList, L"Res/LuoKeRen.png", dxformat);

			D3D12_DESCRIPTOR_HEAP_DESC srvDescriptorHeapDesc = {};
			srvDescriptorHeapDesc.NumDescriptors = 1;
			srvDescriptorHeapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
			srvDescriptorHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
			HRESULT hr = GetDirect3DDevice()->CreateDescriptorHeap(&srvDescriptorHeapDesc, IID_PPV_ARGS(&mesh->mTextureDescriptorHeap));
			if (mesh->mTextureDescriptorHeap) {
				GpuDescriptorHeapDesc heapGpuDesc = {};
				heapGpuDesc.type = srvDescriptorHeapDesc.Type;
				heapGpuDesc.descriptorCount = srvDescriptorHeapDesc.NumDescriptors;
				heapGpuDesc.flags = srvDescriptorHeapDesc.Flags;
				heapGpuDesc.owner = GpuResourceOwnerKind::FeatureOwned;
				heapGpuDesc.tag = "SkinnedSubMeshTextureHeap";
				heapGpuDesc.debugName = L"Skinned SubMesh Texture Heap";
				RegisterDescriptorHeap(mesh->mTextureDescriptorHeap, heapGpuDesc);
			}

			// now we create a shader resource view (descriptor that points to the texture and describes it)
			D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc = {};
			srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
			srvDesc.Format = dxformat;
			srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
			srvDesc.Texture2D.MipLevels = 1;
			GetDirect3DDevice()->CreateShaderResourceView(mesh->mTexture, &srvDesc, mesh->mTextureDescriptorHeap->GetCPUDescriptorHandleForHeapStart());

			//mesh->mPipelineStateObject->mGPUProgram = GPUProgram::GetGPUProgram(L"Res/vs.hlsl", L"Res/fs.hlsl");
			GenSkinedMeshPipelineStateObject(mesh->mPipelineStateObject);


			int vertexBufferSize = sizeof(SkinedMeshVertexData) * mesh->mVertexCount;
			int indexBufferSize = sizeof(unsigned int) * mesh->mIndexCount;
			mesh->mVBO = GenBufferObject(inCmdList, mesh->mVertexData, vertexBufferSize, D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER);
			mesh->mVBO->SetName(L"Vertex Buffer");

			mesh->mIBO = GenBufferObject(inCmdList, mesh->mIndexes, indexBufferSize, D3D12_RESOURCE_STATE_INDEX_BUFFER);
			mesh->mIBO->SetName(L"Index Buffer");

			mesh->mVBOView.BufferLocation = mesh->mVBO->GetGPUVirtualAddress();
			mesh->mVBOView.StrideInBytes = sizeof(SkinedMeshVertexData);
			mesh->mVBOView.SizeInBytes = vertexBufferSize;

			mesh->mIBOView.BufferLocation = mesh->mIBO->GetGPUVirtualAddress();
			mesh->mIBOView.SizeInBytes = indexBufferSize;
			mesh->mIBOView.Format = DXGI_FORMAT_R32_UINT;
			mesh->SetGpuOwnerKind(mesh->mGpuOwnerKind);

			mSubMeshes.push_back(mesh);
		}
		//tpose bone inverse matrix
		fread(mTPoseInverse, sizeof(float)*16, mBoneCount, pFile);
		for (int i = 0; i < mFrameCount; ++i) {
			AnimationFrame* animationFrame = new AnimationFrame;
			fread(animationFrame->mBones, sizeof(float) * 16, mBoneCount, pFile);
			mAnimationFrames.push_back(animationFrame);
		}
		mAnimationTime = 0.0f;
		mCurrentAnimationFrame = mAnimationFrames[0];
		fclose(pFile);
	}
}
bool SkinedMeshSubMesh::PrepareVertexView(D3D12_VERTEX_BUFFER_VIEW& view, bool useImmutableMorphBase) const {
	view = mVBOView;
	if (useImmutableMorphBase) {
		// The compute input is also the immutable base IA stream. Never use
		// the previous output (or allocate transient memory) on a failed dispatch.
		view.BufferLocation = mMorphBaseVertexBuffer ? mMorphBaseVertexBuffer->GetGPUVirtualAddress() : 0;
		return view.BufferLocation != 0;
	}
	if (HasCpuMorphTargets()) {
		const size_t bytes = sizeof(SkinedMeshVertexData) * static_cast<size_t>(mVertexCount);
		const auto snapshot = UploadManager::AllocateTransient(bytes, alignof(SkinedMeshVertexData));
		if (!snapshot) return false;
		memcpy(snapshot.cpuAddress, mVertexData, bytes);
		view.BufferLocation = snapshot.gpuAddress;
	}
	return view.BufferLocation != 0;
}

void SkinedMeshSubMesh::Render(ID3D12GraphicsCommandList* inCmdList, bool useImmutableMorphBase) {
	D3D12_VERTEX_BUFFER_VIEW vertices = {};
	if (!inCmdList || !PrepareVertexView(vertices,useImmutableMorphBase)) return;
	inCmdList->IASetVertexBuffers(0, 1, &vertices);
	if (mIBO == nullptr){
		inCmdList->DrawInstanced(mVertexCount, 1, 0, 0);
	}
	else {
		inCmdList->IASetIndexBuffer(&mIBOView);
		inCmdList->DrawIndexedInstanced(mIndexCount, 1, 0, 0, 0);
	}
}
void SkinedMeshSubMesh::RenderInstanced(ID3D12GraphicsCommandList* inCmdList, UINT instanceCount) {
	D3D12_VERTEX_BUFFER_VIEW vertices = {};
	if (!inCmdList || instanceCount == 0 || !PrepareVertexView(vertices)) {
		return;
	}
	inCmdList->IASetVertexBuffers(0, 1, &vertices);
	if (mIBO == nullptr) {
		inCmdList->DrawInstanced(mVertexCount, instanceCount, 0, 0);
	}
	else {
		inCmdList->IASetIndexBuffer(&mIBOView);
		inCmdList->DrawIndexedInstanced(mIndexCount, instanceCount, 0, 0, 0);
	}
}
bool SkinedMeshComponent::InitFromCgltf(ID3D12GraphicsCommandList* inCmdList, const wchar_t* inFilePath,
	bool loadMorphTargets, bool orderedMorphDispatch) {
	using Clock=std::chrono::steady_clock;
	static const bool trackStartup=GetEnvironmentFlag(L"DX12_STARTUP_PROFILE",false);
	const auto sampleTime=[] { return trackStartup ? Clock::now() : Clock::time_point{}; };
	const auto started=sampleTime();
	CgltfModelData model;
	IsekaiSiegeAssetLoadTrace::Mark("begin_cgltf_read_parse");
	if (!model.LoadGLB(inFilePath, false, loadMorphTargets)) {
		printf("[Cgltf] Failed to load: %s\n", model.error.c_str());
		return false;
	}
	IsekaiSiegeAssetLoadTrace::Mark("cgltf_read_parse_ready");
	const auto parsed=sampleTime();
	Clock::duration uploadTime{};
	size_t uploadBytes=0;

	mBoneCount = 128;
	mFrameRate = 30;
	mFrameCount = 1;
	mMeshCount = (int)model.meshes.size();
	mPlayAnimation = false;
	mUseDoubleSidedMaterial = false;
	mPrimaryMaterialIndex = -1;
	mGltfImages = std::move(model.images);
	mGltfMaterials = model.materials;
	mGltfNodes = std::move(model.nodes);
	mGltfSkins = std::move(model.skins);
	mGltfAnimations = std::move(model.animations);
	mRuntimeSkeletons = std::move(model.runtimeSkeletons);
	mRuntimeAnimationClips = std::move(model.runtimeAnimationClips);
	mRenderItems.clear();

	for (int mi = 0; mi < mMeshCount; ++mi) {
		IsekaiSiegeAssetLoadTrace::Mark("begin_pack_upload_primitive",mi);
		const auto& src = model.meshes[mi];
		const auto maxBufferBytes = static_cast<size_t>((std::numeric_limits<int>::max)());
		if (src.positions.empty() || src.positions.size() > maxBufferBytes / sizeof(SkinedMeshVertexData) ||
			src.indices.empty() || src.indices.size() > maxBufferBytes / sizeof(unsigned int)) {
			fprintf(stderr, "[glTF] unsafe vertex/index buffer size: %ls mesh='%s' primitive=%d\n", inFilePath, src.name.c_str(), src.primitiveIndex);
			return false;
		}
		if (mPrimaryMaterialIndex < 0 && src.materialIndex >= 0) {
			mPrimaryMaterialIndex = src.materialIndex;
		}
		if (src.materialIndex >= 0 &&
			src.materialIndex < static_cast<int>(model.materials.size()) &&
			model.materials[src.materialIndex].doubleSided) {
			mUseDoubleSidedMaterial = true;
		}
		SkinedMeshSubMesh* mesh = new SkinedMeshSubMesh;
		mesh->mMaterialIndex = src.materialIndex;
		mesh->mSourceMeshIndex = src.sourceMeshIndex;
		mesh->mPrimitiveIndex = src.primitiveIndex;
		mesh->mDebugName = src.name;

		mesh->mVertexCount = (int)src.positions.size();
		mesh->mVertexData = new SkinedMeshVertexData[mesh->mVertexCount];
		for (int vi = 0; vi < mesh->mVertexCount; ++vi) {
			mesh->mVertexData[vi].mPosition = src.positions[vi];
			mesh->mVertexData[vi].mTexcoord = src.texcoords[vi];
			mesh->mVertexData[vi].mNormal = src.normals[vi];
			mesh->mVertexData[vi].mTangent = src.tangents[vi];
			mesh->mVertexData[vi].mBone = src.boneIndices[vi];
			mesh->mVertexData[vi].mWeights = src.boneWeights[vi];
		}
		DirectX::XMFLOAT3 localCenterSum = { 0.0f, 0.0f, 0.0f };
		DirectX::XMFLOAT3 localBoundsMin = { FLT_MAX, FLT_MAX, FLT_MAX };
		DirectX::XMFLOAT3 localBoundsMax = { -FLT_MAX, -FLT_MAX, -FLT_MAX };
		for (int vi = 0; vi < mesh->mVertexCount; ++vi) {
			const DirectX::XMFLOAT4& p = mesh->mVertexData[vi].mPosition;
			localCenterSum.x += p.x;
			localCenterSum.y += p.y;
			localCenterSum.z += p.z;
			localBoundsMin.x = (std::min)(localBoundsMin.x, p.x);
			localBoundsMin.y = (std::min)(localBoundsMin.y, p.y);
			localBoundsMin.z = (std::min)(localBoundsMin.z, p.z);
			localBoundsMax.x = (std::max)(localBoundsMax.x, p.x);
			localBoundsMax.y = (std::max)(localBoundsMax.y, p.y);
			localBoundsMax.z = (std::max)(localBoundsMax.z, p.z);
		}
		const float invVertexCount = mesh->mVertexCount > 0 ? (1.0f / static_cast<float>(mesh->mVertexCount)) : 0.0f;
		mesh->mLocalCenter = {
			localCenterSum.x * invVertexCount,
			localCenterSum.y * invVertexCount,
			localCenterSum.z * invVertexCount,
			1.0f
		};
		if (mesh->mVertexCount > 0) {
			mesh->mLocalBoundsMin = { localBoundsMin.x, localBoundsMin.y, localBoundsMin.z, 1.0f };
			mesh->mLocalBoundsMax = { localBoundsMax.x, localBoundsMax.y, localBoundsMax.z, 1.0f };
		}
		static const bool sDisableCpuMorphByDefault = GetEnvironmentFlag(L"DX12_GLTF_DISABLE_CPU_MORPH", false);
		const bool sDisableCpuMorph = !loadMorphTargets && sDisableCpuMorphByDefault;
		static bool sLoggedCpuMorphDisabled = false;
		if (sDisableCpuMorph && !src.morphTargets.empty() && !sLoggedCpuMorphDisabled) {
			printf("[Cgltf] CPU morph VBO disabled by DX12_GLTF_DISABLE_CPU_MORPH=1.\n");
			sLoggedCpuMorphDisabled = true;
		}
		const auto hasDelta = [](const auto& values, float noise) {
			return std::any_of(values.begin(),values.end(),[noise](const auto& v){
				return std::fabs(v.x)>noise || std::fabs(v.y)>noise || std::fabs(v.z)>noise;
			});
		};
		// The unchanged export normal is unit-length; a single float epsilon
		// from subtraction/normalization alone does not warrant a GPU stream.
		// Keep every nonzero position delta, irrespective of authoring scale.
		const bool carriesMorphDeltas = !orderedMorphDispatch || std::any_of(src.morphTargets.begin(),src.morphTargets.end(),
			[&](const auto& target){return hasDelta(target.positionDeltas,0.f) ||
				hasDelta(target.normalDeltas,std::numeric_limits<float>::epsilon());});
		if (!src.morphTargets.empty() && carriesMorphDeltas) {
			bool morphTargetsValid = mesh->mVertexCount > 0;
			for (const CgltfMorphTargetData& target : src.morphTargets) {
				if ((!target.positionDeltas.empty() && target.positionDeltas.size() != static_cast<size_t>(mesh->mVertexCount)) ||
					(!target.normalDeltas.empty() && target.normalDeltas.size() != static_cast<size_t>(mesh->mVertexCount))) {
					morphTargetsValid = false;
					break;
				}
			}
			if (morphTargetsValid) {
				mesh->mBaseMorphVertexData.assign(mesh->mVertexData, mesh->mVertexData + mesh->mVertexCount);
				mesh->mMorphTargets = src.morphTargets;
				mesh->mDefaultMorphWeights = src.defaultMorphWeights;
				mesh->mDefaultMorphWeights.resize(mesh->mMorphTargets.size(), 0.0f);
				mesh->mScratchMorphWeights.resize(mesh->mMorphTargets.size(), 0.0f);
				mesh->mRenderableFlags |= SkinedRenderableFlag_HasMorph;
			}
			else {
				printf("[Cgltf] Warning: skipping morph targets for mesh='%s' primitive=%d because target vertex counts do not match base vertices=%d\n",
					src.name.c_str(),
					src.primitiveIndex,
					mesh->mVertexCount);
			}
		}

		mesh->mIndexCount = (int)src.indices.size();
		mesh->mIndexes = new unsigned int[mesh->mIndexCount];
		memcpy(mesh->mIndexes, src.indices.data(), sizeof(unsigned int) * mesh->mIndexCount);

		// GLTF draws bind material-owned forward PSOs/heaps or the renderer's
		// depth-only shadow pipeline. The submesh only supplies IA buffers.
		// The old binary InitFromFile path still creates its legacy resources.

		int vbs = sizeof(SkinedMeshVertexData) * mesh->mVertexCount;
		int ibs = sizeof(unsigned int) * mesh->mIndexCount;
		const auto uploadStarted=sampleTime();
		static const bool sGpuMorphCompute = GetEnvironmentFlag(L"DX12_GLTF_GPU_MORPH_COMPUTE", false);
		static bool sLoggedGpuMorphCompute = false;
		const bool hasValidMorphTargets = !mesh->mMorphTargets.empty() && !mesh->mBaseMorphVertexData.empty();
		if (hasValidMorphTargets && (sGpuMorphCompute || orderedMorphDispatch) && InitializeGpuMorphResources(inCmdList, *mesh)) {
			if (orderedMorphDispatch) mesh->mVBO->SetName(L"GLTF Authored Corrective Vertex Buffer");
			if (!sLoggedGpuMorphCompute) {
				printf("[Cgltf] GPU morph compute active: source=%s.\n", orderedMorphDispatch ? "authored_asset" : "global_option");
				sLoggedGpuMorphCompute = true;
			}
		}
		else if (hasValidMorphTargets && !sDisableCpuMorph && !orderedMorphDispatch) {
			mesh->mUseCpuMorphVBO = true;
			mesh->mVBO = CreateCpuWritableVertexBuffer(mesh->mVertexData, vbs, &mesh->mMappedMorphVertexData);
			if (mesh->mVBO) {
				mesh->mVBO->SetName(L"GLTF Morph CPU Vertex Buffer");
			}
			else {
				printf("[Cgltf] Warning: CPU morph VBO allocation failed for mesh='%s'; falling back to static VBO.\n", src.name.c_str());
				mesh->mUseCpuMorphVBO = false;
				mesh->mMappedMorphVertexData = nullptr;
				mesh->mVBO = GenBufferObject(inCmdList, mesh->mVertexData, vbs, D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER);
			}
		}
		else {
			if (hasValidMorphTargets && orderedMorphDispatch)
				printf("[Cgltf] Authored corrective GPU allocation unavailable; base mesh only: '%s'.\n", src.name.c_str());
			mesh->mVBO = GenBufferObject(inCmdList, mesh->mVertexData, vbs, D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER);
		}
		mesh->mIBO = GenBufferObject(inCmdList, mesh->mIndexes, ibs, D3D12_RESOURCE_STATE_INDEX_BUFFER);
		if (trackStartup) {
			uploadTime+=Clock::now()-uploadStarted;
			uploadBytes+=static_cast<size_t>(vbs)+static_cast<size_t>(ibs);
		}
		if (!mesh->mVBO || !mesh->mIBO) {
			fprintf(stderr, "[glTF] GPU mesh upload failed: %ls mesh='%s' primitive=%d vertexBytes=%d indexBytes=%d\n",
				inFilePath, src.name.c_str(), src.primitiveIndex, vbs, ibs);
			// The component owns all partial resources, including this primitive;
			// its caller follows the normal deferred cleanup on load failure.
			mSubMeshes.push_back(mesh);
			return false;
		}
		mesh->mVBOView.BufferLocation = mesh->mVBO->GetGPUVirtualAddress();
		mesh->mVBOView.StrideInBytes = sizeof(SkinedMeshVertexData);
		mesh->mVBOView.SizeInBytes = vbs;
		mesh->mIBOView.BufferLocation = mesh->mIBO->GetGPUVirtualAddress();
		mesh->mIBOView.SizeInBytes = ibs;
		mesh->mIBOView.Format = DXGI_FORMAT_R32_UINT;
		mesh->SetGpuOwnerKind(mesh->mGpuOwnerKind);

		mSubMeshes.push_back(mesh);
	}
	const auto packed=sampleTime();

	for (const CgltfMeshInstanceData& instance : model.meshInstances) {
		for (int primitiveOffset = 0; primitiveOffset < instance.primitiveCount; ++primitiveOffset) {
			const int subMeshIndex = instance.firstPrimitiveIndex + primitiveOffset;
			if (subMeshIndex < 0 || subMeshIndex >= static_cast<int>(mSubMeshes.size())) {
				continue;
			}
			SkinedMeshRenderItem item;
			item.mSubMeshIndex = subMeshIndex;
			item.mNodeIndex = instance.nodeIndex;
			item.mSkinIndex = instance.skinIndex;
			item.mMaterialIndex = mSubMeshes[subMeshIndex]->mMaterialIndex;
			item.mWorldMatrix = instance.worldMatrix;
			if (item.mSkinIndex >= 0) {
				mSubMeshes[subMeshIndex]->mRenderableFlags |= SkinedRenderableFlag_HasSkin;
			}
			if (item.mMaterialIndex >= 0 &&
				item.mMaterialIndex < static_cast<int>(mGltfMaterials.size()) &&
				mGltfMaterials[item.mMaterialIndex].alphaMode == CgltfAlphaMode::Blend) {
				mSubMeshes[subMeshIndex]->mRenderableFlags |= SkinedRenderableFlag_AlphaBlend;
			}
			mRenderItems.push_back(item);
		}
	}
	if (mRenderItems.empty()) {
		DirectX::XMFLOAT4X4 identity;
		DirectX::XMStoreFloat4x4(&identity, DirectX::XMMatrixIdentity());
		for (int subMeshIndex = 0; subMeshIndex < static_cast<int>(mSubMeshes.size()); ++subMeshIndex) {
			SkinedMeshRenderItem item;
			item.mSubMeshIndex = subMeshIndex;
			item.mMaterialIndex = mSubMeshes[subMeshIndex]->mMaterialIndex;
			item.mWorldMatrix = identity;
			mRenderItems.push_back(item);
		}
	}
	if (DX12_CGLTF_RENDERITEM_LOG) {
		for (size_t itemIndex = 0; itemIndex < mRenderItems.size() && itemIndex < 8; ++itemIndex) {
			const SkinedMeshRenderItem& item = mRenderItems[itemIndex];
			printf("[Cgltf] RenderItem[%zu] submesh=%d node=%d skin=%d material=%d\n",
				itemIndex,
				item.mSubMeshIndex,
				item.mNodeIndex,
				item.mSkinIndex,
				item.mMaterialIndex);
		}
	}

	// Identity T-pose inverse + single animation frame
	for (int i = 0; i < 128; ++i) {
		mTPoseInverse[i] = {};
		mTPoseInverse[i]._11 = 1; mTPoseInverse[i]._22 = 1;
		mTPoseInverse[i]._33 = 1; mTPoseInverse[i]._44 = 1;
	}
	AnimationFrame* frame = new AnimationFrame;
	memcpy(frame->mBones, mTPoseInverse, sizeof(float) * 16 * 128);
	mAnimationFrames.push_back(frame);
	mCurrentAnimationFrame = frame;
	mAnimationTime = 0.0f;

	size_t maxRuntimeJointCount = 0;
	for (const CgltfRuntimeSkeletonData& skeleton : mRuntimeSkeletons) {
		maxRuntimeJointCount = (std::max)(maxRuntimeJointCount, skeleton.joints.size());
	}
	if (trackStartup) {
		const auto ms=[](Clock::duration dt) { return std::chrono::duration<double,std::milli>(dt).count(); };
		printf("[Startup] GLTF mesh phases parseMs=%.3f packMs=%.3f uploadRecordMs=%.3f itemsMs=%.3f primitives=%d vertexIndexBytes=%zu legacyPipeline=0 path=%ls\n",
			ms(parsed-started),ms(packed-parsed-uploadTime),ms(uploadTime),ms(Clock::now()-packed),
			mMeshCount,uploadBytes,inFilePath);
	}
	printf("[Cgltf] Created %d submeshes, %zu renderItems, legacyBones=%d runtimeSkeletons=%zu maxRuntimeJoints=%zu paletteLimit=256 doubleSided=%d\n",
		mMeshCount,
		mRenderItems.size(),
		mBoneCount,
		mRuntimeSkeletons.size(),
		maxRuntimeJointCount,
		mUseDoubleSidedMaterial ? 1 : 0);
	return true;
}

namespace {
bool IsRuntimeGltfAnimationPathForMesh(const std::string& path) {
	return path == "translation" || path == "rotation" || path == "scale";
}

bool IsRuntimeGltfNodeAnimationPathForMesh(const std::string& path) {
	return IsRuntimeGltfAnimationPathForMesh(path) || path == "weights";
}

std::string NormalizeExternalAnimationJointName(const std::string& name) {
	if (name.empty()) {
		return {};
	}
	size_t leafStart = name.find_last_of(":|/\\");
	std::string leaf = leafStart == std::string::npos ? name : name.substr(leafStart + 1);
	const size_t dot = leaf.find_last_of('.');
	if (dot != std::string::npos && dot + 1 < leaf.size()) {
		bool numericSuffix = true;
		for (size_t i = dot + 1; i < leaf.size(); ++i) {
			if (!std::isdigit(static_cast<unsigned char>(leaf[i]))) {
				numericSuffix = false;
				break;
			}
		}
		if (numericSuffix) {
			leaf.resize(dot);
		}
	}

	std::string normalized;
	normalized.reserve(leaf.size());
	for (char c : leaf) {
		const unsigned char uc = static_cast<unsigned char>(c);
		if (std::isalnum(uc)) {
			normalized.push_back(static_cast<char>(std::tolower(uc)));
		}
	}
	return normalized;
}

int FindRuntimeJointByName(const CgltfRuntimeSkeletonData& skeleton, const std::string& name) {
	if (name.empty()) {
		return -1;
	}
	for (size_t jointIndex = 0; jointIndex < skeleton.joints.size(); ++jointIndex) {
		if (skeleton.joints[jointIndex].name == name) {
			return static_cast<int>(jointIndex);
		}
	}
	const std::string normalizedName = NormalizeExternalAnimationJointName(name);
	if (normalizedName.empty()) {
		return -1;
	}
	for (size_t jointIndex = 0; jointIndex < skeleton.joints.size(); ++jointIndex) {
		if (NormalizeExternalAnimationJointName(skeleton.joints[jointIndex].name) == normalizedName) {
			return static_cast<int>(jointIndex);
		}
	}
	return -1;
}

int FindGltfNodeByName(const std::vector<CgltfNodeData>& nodes, const std::string& name) {
	if (name.empty()) {
		return -1;
	}
	for (size_t nodeIndex = 0; nodeIndex < nodes.size(); ++nodeIndex) {
		if (nodes[nodeIndex].name == name) {
			return static_cast<int>(nodeIndex);
		}
	}
	const std::string normalizedName = NormalizeExternalAnimationJointName(name);
	if (normalizedName.empty()) {
		return -1;
	}
	for (size_t nodeIndex = 0; nodeIndex < nodes.size(); ++nodeIndex) {
		if (NormalizeExternalAnimationJointName(nodes[nodeIndex].name) == normalizedName) {
			return static_cast<int>(nodeIndex);
		}
	}
	return -1;
}

CgltfRuntimeAnimationChannelData MakeExternalRuntimeAnimationChannel(
	const CgltfAnimationChannelData& source,
	int targetNodeIndex,
	int targetJointIndex) {
	CgltfRuntimeAnimationChannelData channel;
	channel.targetNodeIndex = targetNodeIndex;
	channel.targetJointIndex = targetJointIndex;
	channel.targetPath = source.targetPath;
	channel.interpolation = source.interpolation;
	channel.keyCount = source.keyCount;
	channel.outputValueCount = source.outputValueCount;
	channel.outputComponentCount = source.outputComponentCount;
	channel.morphTargetCount = source.morphTargetCount;
	channel.startTime = source.startTime;
	channel.endTime = source.endTime;
	channel.inputTimes = source.inputTimes;
	channel.outputValues = source.outputValues;
	channel.outputScalars = source.outputScalars;
	return channel;
}

CgltfAnimationChannelData MakeExternalNodeAnimationChannel(
	const CgltfAnimationChannelData& source,
	int targetNodeIndex) {
	CgltfAnimationChannelData channel = source;
	channel.targetNodeIndex = targetNodeIndex;
	return channel;
}

std::string DescribeExternalAnimationChannel(
	const CgltfAnimationChannelData& channel,
	const std::vector<CgltfNodeData>& sourceNodes,
	const char* reason) {
	std::string label = reason ? reason : "unmapped";
	label += ": node=";
	if (channel.targetNodeIndex >= 0 && channel.targetNodeIndex < static_cast<int>(sourceNodes.size())) {
		const std::string& nodeName = sourceNodes[channel.targetNodeIndex].name;
		label += nodeName.empty() ? std::string("<unnamed>") : nodeName;
	}
	else {
		label += std::to_string(channel.targetNodeIndex);
	}
	label += " path=";
	label += channel.targetPath.empty() ? "<none>" : channel.targetPath;
	return label;
}
}

bool SkinedMeshComponent::AppendAnimationClipsFromCgltf(const wchar_t* inFilePath) {
	if (!inFilePath || inFilePath[0] == L'\0') {
		return false;
	}
	if (mRuntimeSkeletons.empty()) {
		printf("[Cgltf] External animation skipped: target mesh has no runtime skeletons.\n");
		return false;
	}

	CgltfModelData animationModel;
    if (!animationModel.LoadGLB(inFilePath, true)) {
        printf("[Cgltf] Failed to load external animation: %s\n", animationModel.error.c_str());
        return false;
    }
	if (animationModel.animations.empty()) {
		printf("[Cgltf] External animation file has no animations: %ls\n", inFilePath);
		return false;
	}

	size_t appendedClipCount = 0;
	size_t duplicateClipCount = 0;
	int totalMappedChannels = 0;
	int totalUnmappedChannels = 0;
	const int preferredAnimationIndex = FindPreferredExternalAnimationIndex(inFilePath, animationModel.animations);
	if (preferredAnimationIndex >= 0) {
		printf("[Cgltf] External animation multi-clip select: file='%ls' selected=%d/%zu name='%s' via file-stem match.\n",
			inFilePath,
			preferredAnimationIndex,
			animationModel.animations.size(),
			animationModel.animations[static_cast<size_t>(preferredAnimationIndex)].name.c_str());
	}
	static const bool sDedupeExternalAnimationClips = GetEnvironmentFlag(L"DX12_PLAYER_GLTF_ANIMATION_DEDUP", true);
	for (size_t animationIndex = 0; animationIndex < animationModel.animations.size(); ++animationIndex) {
		if (preferredAnimationIndex >= 0 &&
			static_cast<int>(animationIndex) != preferredAnimationIndex) {
			continue;
		}
		const CgltfAnimationData& animation = animationModel.animations[animationIndex];
		const std::string sourceClipName = MakeExternalAnimationClipName(
			inFilePath,
			animation,
			animationIndex,
			animationModel.animations.size(),
			mRuntimeAnimationClips.size(),
			preferredAnimationIndex >= 0);
		if (sDedupeExternalAnimationClips &&
			HasRuntimeClipWithCanonicalName(mRuntimeAnimationClips, sourceClipName, animation.duration)) {
			++duplicateClipCount;
			continue;
		}
		int remappedSourceAnimationIndex = -1;
		if (!mRuntimeSkeletons.empty()) {
			const CgltfRuntimeSkeletonData& primarySkeleton = mRuntimeSkeletons.front();
			CgltfAnimationData remappedAnimation;
			remappedAnimation.name = sourceClipName;
			remappedAnimation.startTime = animation.startTime;
			remappedAnimation.duration = animation.duration;
			for (const CgltfAnimationChannelData& sourceChannel : animation.channels) {
				if (sourceChannel.targetNodeIndex < 0 ||
					sourceChannel.targetNodeIndex >= static_cast<int>(animationModel.nodes.size())) {
					continue;
				}
				const std::string& sourceNodeName = animationModel.nodes[sourceChannel.targetNodeIndex].name;
				if (sourceChannel.targetPath == "weights") {
					const int targetNodeIndex = FindGltfNodeByName(mGltfNodes, sourceNodeName);
					if (targetNodeIndex >= 0) {
						remappedAnimation.channels.push_back(MakeExternalNodeAnimationChannel(sourceChannel, targetNodeIndex));
					}
					continue;
				}
				const int targetJointIndex = FindRuntimeJointByName(primarySkeleton, sourceNodeName);
				if (targetJointIndex < 0 || !IsRuntimeGltfAnimationPathForMesh(sourceChannel.targetPath)) {
					continue;
				}
				const int targetNodeIndex =
					targetJointIndex < static_cast<int>(primarySkeleton.joints.size())
						? primarySkeleton.joints[targetJointIndex].nodeIndex
						: -1;
				if (targetNodeIndex >= 0) {
					remappedAnimation.channels.push_back(MakeExternalNodeAnimationChannel(sourceChannel, targetNodeIndex));
				}
			}
			if (!remappedAnimation.channels.empty()) {
				remappedSourceAnimationIndex = static_cast<int>(mGltfAnimations.size());
				mGltfAnimations.push_back(std::move(remappedAnimation));
			}
		}
		for (size_t skeletonIndex = 0; skeletonIndex < mRuntimeSkeletons.size(); ++skeletonIndex) {
			const CgltfRuntimeSkeletonData& skeleton = mRuntimeSkeletons[skeletonIndex];
			std::vector<std::string> unmappedExamples;
			CgltfRuntimeAnimationClipData clip;
			clip.name = sourceClipName;
			clip.sourceAnimationIndex = remappedSourceAnimationIndex;
			clip.skeletonIndex = static_cast<int>(skeletonIndex);
			clip.startTime = animation.startTime;
			clip.endTime = animation.duration;
			clip.duration = animation.duration;

			for (const CgltfAnimationChannelData& sourceChannel : animation.channels) {
				if (sourceChannel.targetNodeIndex < 0 ||
					sourceChannel.targetNodeIndex >= static_cast<int>(animationModel.nodes.size())) {
					++clip.unmappedChannelCount;
					if (unmappedExamples.size() < 5) {
						unmappedExamples.push_back(DescribeExternalAnimationChannel(sourceChannel, animationModel.nodes, "invalid-node"));
					}
					continue;
				}
				const std::string& sourceNodeName = animationModel.nodes[sourceChannel.targetNodeIndex].name;
				const int targetJointIndex = FindRuntimeJointByName(skeleton, sourceNodeName);
				if (targetJointIndex < 0 || !IsRuntimeGltfNodeAnimationPathForMesh(sourceChannel.targetPath)) {
					++clip.unmappedChannelCount;
					if (unmappedExamples.size() < 5) {
						unmappedExamples.push_back(DescribeExternalAnimationChannel(
							sourceChannel,
							animationModel.nodes,
							targetJointIndex < 0 ? "missing-joint" : "unsupported-path"));
					}
					continue;
				}
				if (sourceChannel.targetPath == "weights") {
					++clip.unmappedChannelCount;
					if (unmappedExamples.size() < 5) {
						unmappedExamples.push_back(DescribeExternalAnimationChannel(
							sourceChannel,
							animationModel.nodes,
							"runtime-palette-skip-weights"));
					}
					continue;
				}
				const int targetNodeIndex =
					targetJointIndex < static_cast<int>(skeleton.joints.size())
						? skeleton.joints[targetJointIndex].nodeIndex
						: -1;
				if (sourceChannel.targetPath == "translation") {
					++clip.translationChannelCount;
				}
				else if (sourceChannel.targetPath == "rotation") {
					++clip.rotationChannelCount;
				}
				else if (sourceChannel.targetPath == "scale") {
					++clip.scaleChannelCount;
				}
				++clip.mappedChannelCount;
				if (clip.mappedChannelCount == 1 || sourceChannel.startTime < clip.startTime) {
					clip.startTime = sourceChannel.startTime;
				}
				if (sourceChannel.endTime > clip.endTime) {
					clip.endTime = sourceChannel.endTime;
					clip.duration = sourceChannel.endTime;
				}
				clip.channels.push_back(MakeExternalRuntimeAnimationChannel(sourceChannel, targetNodeIndex, targetJointIndex));
			}

			totalMappedChannels += clip.mappedChannelCount;
			totalUnmappedChannels += clip.unmappedChannelCount;
			if (clip.mappedChannelCount <= 0) {
				printf("[Cgltf] External animation clip skipped: name='%s' skeleton=%zu mapped=0 unmapped=%d. Check bone names/exported armature.\n",
					clip.name.c_str(),
					skeletonIndex,
					clip.unmappedChannelCount);
				continue;
			}
			printf("[Cgltf] External animation clip mapped: name='%s' skeleton=%zu duration=%.3f range=(%.3f, %.3f) mapped=%d unmapped=%d T/R/S=%d/%d/%d.\n",
				clip.name.c_str(),
				skeletonIndex,
				clip.duration,
				clip.startTime,
				clip.endTime,
				clip.mappedChannelCount,
				clip.unmappedChannelCount,
				clip.translationChannelCount,
				clip.rotationChannelCount,
				clip.scaleChannelCount);
			if (!unmappedExamples.empty()) {
				printf("[Cgltf] External animation unmapped examples: '%s'",
					unmappedExamples.front().c_str());
				for (size_t exampleIndex = 1; exampleIndex < unmappedExamples.size(); ++exampleIndex) {
					printf(" | '%s'", unmappedExamples[exampleIndex].c_str());
				}
				printf("\n");
			}
			mRuntimeAnimationClips.push_back(std::move(clip));
			++appendedClipCount;
		}
	}

	if (duplicateClipCount > 0) {
		printf("[Cgltf] External animation dedupe: file='%ls' skippedDuplicateClips=%zu. Override with DX12_PLAYER_GLTF_ANIMATION_DEDUP=0.\n",
			inFilePath,
			duplicateClipCount);
	}
	printf("[Cgltf] External animation import: file='%ls' appendedClips=%zu mapped=%d unmapped=%d totalRuntimeClips=%zu.\n",
		inFilePath,
		appendedClipCount,
		totalMappedChannels,
		totalUnmappedChannels,
		mRuntimeAnimationClips.size());
	return appendedClipCount > 0;
}

void SkinedMeshComponent::ReleaseOwnedGpuResources(const char* reason) {
	for (SkinedMeshSubMesh* subMesh : mSubMeshes) {
		if (subMesh) {
			subMesh->ReleaseOwnedGpuResources(reason);
		}
	}
}

void SkinedMeshComponent::Update(float inDeltaTime) {
	static int frame_index = 0;
	static float frameTime = 1.0f / (float)mFrameCount;
	if (false == mPlayAnimation) {
		return;
	}
	mAnimationTime += inDeltaTime;
	while (mAnimationTime > frameTime) {
		mAnimationTime -= frameTime;
		frame_index++;
	}
	while (frame_index >= mFrameCount) {
		frame_index -= mFrameCount;
	}
	mCurrentAnimationFrame = mAnimationFrames[frame_index];
}
