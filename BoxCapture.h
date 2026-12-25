/*
Interview Review Notes / 面接レビュー注釈
JP: このファイルはプロジェクト固有のエンジン実装です。面接レビュー時に責務と安全境界が読み取れるよう、要点を日英で残しています。
EN: This file is project-owned engine code. The bilingual notes make responsibilities and safety boundaries visible during interview review.
Focus: project engine module.
*/

#pragma once
#include "utils.h"
#include "Direct3D12.h"
class BoxCapture {
public:
	ID3D12DescriptorHeap * mRTVDescriptorHeap, * mCSRVDescriptorHeap, * mDRTVDescriptorHeap;
	D3D12_CPU_DESCRIPTOR_HANDLE mRTV[6][5],mDRTV[6][5];
	ID3D12Resource* mCubeMapBuffer,*mCubeMapDSBuffer;
	DXGI_FORMAT mFormat;
	int mSize;
	int mMipmapLevelNum;
	BoxCapture();
	void Init(int inResolution = 512, DXGI_FORMAT inFormat = DXGI_FORMAT_R32G32B32A32_FLOAT, int inMipmapLevelNum = 1);
	void Shutdown();
};
