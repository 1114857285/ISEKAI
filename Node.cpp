/*
Interview Review Notes / 面接レビュー注釈
JP: アセットとコンテンツの読み込み層です。デモ時も元アセットを壊さないことを安全条件にしています。
EN: Asset and content loading layer. Demo workflows keep original assets non-mutated as a safety rule.
Focus: asset and content pipeline.
*/

#include "Node.h"
#include "Camera.h"
#include "Material.h"
#include "UploadManager.h"
#include <cstdio>
Node::Node() {
	mStaticMeshComponent = nullptr; 
	mSkinedMeshComponent = nullptr;
	mMat4UniformBufferData = new Mat4UniformBufferData(1024);
	mMat4UniformBufferData->SetGpuOwnerKind(GpuResourceOwnerKind::FeatureOwned,
		"NodeMat4UniformBuffer",
		L"Node Mat4 Constant Buffer");
	mModelMatrix = DirectX::XMMatrixIdentity();
}
void Node::UpdateConstantBufferData(DirectX::XMMATRIX& inProjectionMatrix, DirectX::XMMATRIX& inViewMatrix) {
	mMat4UniformBufferData->SetMat4(0, &inProjectionMatrix);
	mMat4UniformBufferData->SetMat4(1, &inViewMatrix);
}
void Node::SetPosition(float inX, float inY, float inZ) {
	mModelMatrix = DirectX::XMMatrixTranslation(inX, inY, inZ);
}
void Node::Draw(ID3D12GraphicsCommandList* inCommandList, DirectX::XMMATRIX& inProjectionMatrix, Camera& inCamera, DXGI_FORMAT inColorRTFormat, DXGI_FORMAT inDSRTFormat, RenderCommandStateCache* inStateCache) {
	DirectX::XMFLOAT4X4 tempMatrix;
	XMStoreFloat4x4(&tempMatrix, inProjectionMatrix);
	mMat4UniformBufferData->SetMat4(0, &tempMatrix);
	XMStoreFloat4x4(&tempMatrix, inCamera.mViewMatrix);
	mMat4UniformBufferData->SetMat4(1, &tempMatrix);
	XMStoreFloat4x4(&tempMatrix, mModelMatrix);
	mMat4UniformBufferData->SetMat4(2, &tempMatrix);
	DirectX::XMVECTOR determinant;
	DirectX::XMMATRIX inverseMatrix = DirectX::XMMatrixInverse(&determinant, mModelMatrix);
	if (DirectX::XMVectorGetX(determinant) != 0.0f) {
		DirectX::XMMATRIX transposedInverseMatrix = DirectX::XMMatrixTranspose(inverseMatrix);
		XMStoreFloat4x4(&tempMatrix, transposedInverseMatrix);
		mMat4UniformBufferData->SetMat4(3, &tempMatrix);
	}
	if (!inCommandList || !mStaticMeshComponent || !mStaticMeshComponent->mMaterial) return;
	const auto matrixGpuVA = UploadManager::UploadTransientConstants(mMat4UniformBufferData->mData,
		4 * sizeof(DirectX::XMFLOAT4X4));
	if (!matrixGpuVA) {
		std::fprintf(stderr, "[Node] Draw matrices could not be uploaded.\n");
		return;
	}
	auto* material = mStaticMeshComponent->mMaterial;
	material->EnableFrameSafeBindings();
	if (!material->Active(inCommandList, mStaticMeshComponent->mVertexDataSize, inColorRTFormat, inDSRTFormat, inStateCache)) return;
	if (inStateCache) inStateCache->SetRootConstantBufferView(inCommandList, 0, matrixGpuVA);
	else inCommandList->SetGraphicsRootConstantBufferView(0, matrixGpuVA);
	mStaticMeshComponent->Render(inCommandList);

	/*ID3D12DescriptorHeap* descriptorHeaps[] = {
		sGroundNode->mStaticMeshComponent->mPipelineStateObject->mVertexCBVDescriptorHeap
		//,sGroundNode->mStaticMeshComponent->mPipelineStateObject->mPixelCBVDescriptorHeap
		,sGroundNode->mStaticMeshComponent->mPipelineStateObject->mPixelSRVDescriptorHeap
	};
	UINT descriptorHeapCount = _countof(descriptorHeaps);
	cmdList->SetDescriptorHeaps(descriptorHeapCount, descriptorHeaps);*/
	//cmdList->SetGraphicsRootConstantBufferView(1, sGroundNode->mStaticMeshComponent->mPipelineStateObject->mCBs[1]->GetGPUVirtualAddress());
	//cmdList->SetGraphicsRootConstantBufferView(2, sGroundNode->mStaticMeshComponent->mPipelineStateObject->mCBs[2]->GetGPUVirtualAddress());
	//cmdList->SetGraphicsRootDescriptorTable(0, sGroundNode->mStaticMeshComponent->mPipelineStateObject->mVertexCBVDescriptorHeap->GetGPUDescriptorHandleForHeapStart());
	//cmdList->SetGraphicsRootDescriptorTable(1, sGroundNode->mStaticMeshComponent->mPipelineStateObject->mPixelCBVDescriptorHeap->GetGPUDescriptorHandleForHeapStart());
	
}
