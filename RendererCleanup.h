/*
Interview Review Notes / 面接レビュー注釈
JP: レンダリング系サブシステムです。AI 証拠化では最終画面だけでなく、段階別の描画情報も参照対象になります。
EN: Rendering subsystem. AI evidence can refer to staged render data, not only final screenshots.
Focus: rendering subsystem.
*/

#pragma once

#include <vector>

class Material;
class Node;
class StaticMeshComponent;
class SkinedMeshComponent;
struct Mat4UniformBufferData;

void DeleteMat4UniformBufferCpu(Mat4UniformBufferData*& buffer);
void DeleteMaterialCpu(Material*& material);
void DeleteMaterialListCpu(std::vector<Material*>& materials, Material* skipMaterial = nullptr);
void DeleteStaticMeshComponentCpu(StaticMeshComponent*& mesh);
void DeleteSkinedMeshComponentCpu(SkinedMeshComponent*& mesh);
void DeleteNodeCpu(Node*& node);
