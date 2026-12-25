/*
Interview Review Notes / 面接レビュー注釈
JP: このファイルはプロジェクト固有のエンジン実装です。面接レビュー時に責務と安全境界が読み取れるよう、要点を日英で残しています。
EN: This file is project-owned engine code. The bilingual notes make responsibilities and safety boundaries visible during interview review.
Focus: project engine module.
*/

#pragma once
#include "Utils.h"
#include "Direct3D12.h"
ID3D12Resource* CaptureProceduralSky(ID3D12GraphicsCommandList* cmd, int resolution, LPCTSTR skyShader);
ID3D12Resource* LoadHDRICubeMapFromFile(ID3D12GraphicsCommandList *inCommandList, const char* inFilePath,int inCubeMapResolution,
	LPCTSTR inVSFilePath = L"Res/SkyBoxvs.hlsl", LPCTSTR inFSFilePath = L"Res/Texture2D2CubeMap.hlsl");
ID3D12Resource* CaptureDiffuseIrradiance(ID3D12GraphicsCommandList* inCommandList, ID3D12Resource* inSrcCubeMap,int inCubeMapResolution,
	LPCTSTR inVSFilePath = L"Res/SkyBoxvs.hlsl", LPCTSTR inFSFilePath = L"Res/CaptureDiffuseIrradiance.hlsl");
ID3D12Resource* CapturePrefilteredColor(ID3D12GraphicsCommandList* inCommandList, ID3D12Resource* inSrcCubeMap, int inCubeMapResolution,
	LPCTSTR inVSFilePath = L"Res/SkyBoxvs.hlsl", LPCTSTR inFSFilePath = L"Res/CapturePrefilteredColor.hlsl");
ID3D12Resource* GenerateBRDF(ID3D12GraphicsCommandList* inCommandList, int inResolution=512, LPCTSTR inVSFilePath = L"Res/fsqvs.hlsl", LPCTSTR inFSFilePath = L"Res/CaptureBRDF.hlsl");
