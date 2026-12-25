/*
Interview Review Notes / 面接レビュー注釈
JP: このファイルはプロジェクト固有のエンジン実装です。面接レビュー時に責務と安全境界が読み取れるよう、要点を日英で残しています。
EN: This file is project-owned engine code. The bilingual notes make responsibilities and safety boundaries visible during interview review.
Focus: project engine module.
*/

#pragma once
#include "Utils.h"
class Camera {
public:
	float mDistanceFromTarget;
	float mRotateAngle;
	DirectX::XMVECTOR mInitialViewDirection,mViewDirection,mPosition;
	DirectX::XMMATRIX mViewMatrix;
	void Init(DirectX::XMVECTOR inTargetPosition, float inDistanceFromTarget, DirectX::XMVECTOR inViewDirection);
	void Update(DirectX::XMVECTOR inTargetPosition,float inDistanceFromTarget,DirectX::XMVECTOR inViewDirection);
	void RoundRotate(float inDeltaTime, DirectX::XMVECTOR inTargetPosition, float inDistanceFromTarget, float inRotateSpeed);
};