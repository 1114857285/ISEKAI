/*
Interview Review Notes / 面接レビュー注釈
JP: アセットとコンテンツの読み込み層です。デモ時も元アセットを壊さないことを安全条件にしています。
EN: Asset and content loading layer. Demo workflows keep original assets non-mutated as a safety rule.
Focus: asset and content pipeline.
*/

#include "VfxGraphAsset.h"
#include "NiagaraT3dBindings.h"
#include "NiagaraLocalResources.h"
#include "NiagaraCompiledParticleColor.h"
#include "NiagaraCompiledParticleDynamics.h"
#include "IsekaiWorldUnits.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <limits>
#include <set>
#include <sstream>
#include <string_view>
#include <system_error>
#include <vector>

using namespace DirectX;

namespace {
	std::string Trim(std::string value) {
		size_t begin = 0;
		while (begin < value.size() && std::isspace(static_cast<unsigned char>(value[begin]))) {
			++begin;
		}
		size_t end = value.size();
		while (end > begin && std::isspace(static_cast<unsigned char>(value[end - 1]))) {
			--end;
		}
		return value.substr(begin, end - begin);
	}

	std::string Lower(std::string value) {
		for (char& ch : value) {
			ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
		}
		return value;
	}

	bool StartsWithNoCase(const std::string& text, const char* prefix) {
		const std::string lowerText = Lower(text);
		const std::string lowerPrefix = Lower(prefix ? prefix : "");
		return lowerText.rfind(lowerPrefix, 0) == 0;
	}

	bool ContainsNoCase(const std::string& text, const char* needle) {
		return Lower(text).find(Lower(needle ? needle : "")) != std::string::npos;
	}

	bool ParseFloat(std::string_view text, float& outValue) {
		const char* begin = text.data();
		const char* end = begin + text.size();
		auto result = std::from_chars(begin, end, outValue);
		return result.ec == std::errc() && result.ptr != begin;
	}

	bool ParseInt(std::string_view text, int& outValue) {
		const char* begin = text.data();
		const char* end = begin + text.size();
		auto result = std::from_chars(begin, end, outValue);
		return result.ec == std::errc() && result.ptr != begin;
	}

	bool ParseBool(std::string_view text, bool& outValue) {
		const std::string lower = Lower(Trim(std::string(text)));
		if (lower == "1" || lower == "true" || lower == "yes" || lower == "on") {
			outValue = true;
			return true;
		}
		if (lower == "0" || lower == "false" || lower == "no" || lower == "off") {
			outValue = false;
			return true;
		}
		return false;
	}

	bool ReadTextFileWithBom(const char* path, std::string& outText) {
		outText.clear();
		std::ifstream file(path ? path : "", std::ios::binary);
		if (!file.is_open()) {
			return false;
		}
		file.seekg(0, std::ios::end);
		const std::streamoff size = file.tellg();
		file.seekg(0, std::ios::beg);
		if (size <= 0) {
			return true;
		}
		std::vector<unsigned char> bytes(static_cast<size_t>(size));
		file.read(reinterpret_cast<char*>(bytes.data()), size);
		if (bytes.size() >= 2 && ((bytes[0] == 0xFF && bytes[1] == 0xFE) ||
			(bytes[0] == 0xFE && bytes[1] == 0xFF))) {
			if (bytes.size() % 2) return false;
			const bool little = bytes[0] == 0xFF;
			auto unit = [&](size_t i) -> uint32_t {
				return little ? bytes[i] | (uint32_t(bytes[i+1]) << 8) : (uint32_t(bytes[i]) << 8) | bytes[i+1];
			};
			outText.reserve(bytes.size() / 2);
			for (size_t i = 2; i + 1 < bytes.size(); i += 2) {
				uint32_t ch = unit(i);
				if (ch >= 0xd800 && ch <= 0xdbff) {
					if (i+3 >= bytes.size()) return false;
					const auto lo = unit(i+2);
					if (lo < 0xdc00 || lo > 0xdfff) return false;
					ch = 0x10000 + ((ch-0xd800)<<10) + lo-0xdc00; i+=2;
				} else if (ch >= 0xdc00 && ch <= 0xdfff) return false;
				if (ch < 0x80) { outText.push_back(static_cast<char>(ch)); continue; }
				if (ch >= 0x10000) {
					outText.push_back(static_cast<char>(0xf0 | ch>>18));
					outText.push_back(static_cast<char>(0x80 | ((ch>>12)&63)));
				} else if (ch >= 0x800) outText.push_back(static_cast<char>(0xe0 | ch>>12));
				else { outText.push_back(static_cast<char>(0xc0 | ch>>6)); }
				if (ch >= 0x800) outText.push_back(static_cast<char>(0x80 | ((ch>>6)&63)));
				outText.push_back(static_cast<char>(0x80 | (ch&63)));
			}
			return true;
		}
		size_t offset = 0;
		if (bytes.size() >= 3 && bytes[0] == 0xEF && bytes[1] == 0xBB && bytes[2] == 0xBF) {
			offset = 3;
		}
		outText.assign(reinterpret_cast<const char*>(bytes.data() + offset), bytes.size() - offset);
		return true;
	}

	std::vector<std::string> SplitTokens(const std::string& value) {
		std::istringstream stream(value);
		std::vector<std::string> tokens;
		std::string token;
		while (stream >> token) {
			tokens.push_back(token);
		}
		return tokens;
	}

	float Clamp01(float value) {
		return (std::max)(0.0f, (std::min)(value, 1.0f));
	}

	float Lerp(float a, float b, float t) {
		return a + (b - a) * t;
	}

	XMFLOAT4 Lerp4(const XMFLOAT4& a, const XMFLOAT4& b, float t) {
		return {
			Lerp(a.x, b.x, t),
			Lerp(a.y, b.y, t),
			Lerp(a.z, b.z, t),
			Lerp(a.w, b.w, t)
		};
	}

	XMFLOAT2 Lerp2(const XMFLOAT2& a, const XMFLOAT2& b, float t) {
		return {
			Lerp(a.x, b.x, t),
			Lerp(a.y, b.y, t)
		};
	}

	void SortCurve(VfxFloatCurve& curve) {
		std::sort(curve.keys.begin(), curve.keys.end(), [](const VfxFloatKey& a, const VfxFloatKey& b) {
			return a.time < b.time;
		});
	}

	void SortCurve(VfxColorCurve& curve) {
		std::sort(curve.keys.begin(), curve.keys.end(), [](const VfxColorKey& a, const VfxColorKey& b) {
			return a.time < b.time;
		});
	}

	void SortCurve(VfxVector2Curve& curve) {
		std::sort(curve.keys.begin(), curve.keys.end(), [](const VfxVector2Key& a, const VfxVector2Key& b) {
			return a.time < b.time;
		});
	}

	bool ParseFloatRange(const std::string& value, float& outMin, float& outMax) {
		const std::vector<std::string> tokens = SplitTokens(value);
		if (tokens.empty()) {
			return false;
		}
		float first = 0.0f;
		if (!ParseFloat(tokens[0], first)) {
			return false;
		}
		float second = first;
		if (tokens.size() > 1) {
			ParseFloat(tokens[1], second);
		}
		outMin = first;
		outMax = second;
		return true;
	}

	bool ParseFloat3(const std::string& value, XMFLOAT3& outValue) {
		const std::vector<std::string> tokens = SplitTokens(value);
		if (tokens.size() < 3) {
			return false;
		}
		float x = 0.0f;
		float y = 0.0f;
		float z = 0.0f;
		if (!ParseFloat(tokens[0], x) || !ParseFloat(tokens[1], y) || !ParseFloat(tokens[2], z)) {
			return false;
		}
		outValue = { x, y, z };
		return true;
	}

	bool ParseColor4Tokens(const std::vector<std::string>& tokens, size_t offset, XMFLOAT4& outColor) {
		if (offset + 3 >= tokens.size()) {
			return false;
		}
		float r = 0.0f;
		float g = 0.0f;
		float b = 0.0f;
		float a = 1.0f;
		if (!ParseFloat(tokens[offset], r) ||
			!ParseFloat(tokens[offset + 1], g) ||
			!ParseFloat(tokens[offset + 2], b)) {
			return false;
		}
		ParseFloat(tokens[offset + 3], a);
		outColor = { r, g, b, a };
		return true;
	}

	bool ParseFloatCurve(const std::string& value, VfxFloatCurve& outCurve) {
		const std::vector<std::string> tokens = SplitTokens(value);
		if (tokens.size() < 2 || (tokens.size() % 2) != 0) {
			return false;
		}
		outCurve.keys.clear();
		for (size_t i = 0; i + 1 < tokens.size(); i += 2) {
			VfxFloatKey key = {};
			if (!ParseFloat(tokens[i], key.time) || !ParseFloat(tokens[i + 1], key.value)) {
				return false;
			}
			outCurve.keys.push_back(key);
		}
		SortCurve(outCurve);
		return true;
	}

	bool ParseColorCurve(const std::string& value, VfxColorCurve& outCurve) {
		const std::vector<std::string> tokens = SplitTokens(value);
		if (tokens.size() < 5 || (tokens.size() % 5) != 0) {
			return false;
		}
		outCurve.keys.clear();
		for (size_t i = 0; i + 4 < tokens.size(); i += 5) {
			VfxColorKey key = {};
			if (!ParseFloat(tokens[i], key.time) || !ParseColor4Tokens(tokens, i + 1, key.value)) {
				return false;
			}
			outCurve.keys.push_back(key);
		}
		SortCurve(outCurve);
		return true;
	}

	bool ParseVector2Curve(const std::string& value, VfxVector2Curve& outCurve) {
		const std::vector<std::string> tokens = SplitTokens(value);
		if (tokens.size() < 3 || (tokens.size() % 3) != 0) {
			return false;
		}
		outCurve.keys.clear();
		for (size_t i = 0; i + 2 < tokens.size(); i += 3) {
			VfxVector2Key key = {};
			if (!ParseFloat(tokens[i], key.time) ||
				!ParseFloat(tokens[i + 1], key.value.x) ||
				!ParseFloat(tokens[i + 2], key.value.y)) {
				return false;
			}
			outCurve.keys.push_back(key);
		}
		SortCurve(outCurve);
		return true;
	}

	VfxParticleShape ParseShape(const std::string& value, VfxParticleShape fallback) {
		const std::string lower = Lower(value);
		if (lower == "spark") return VfxParticleShape::Spark;
		if (lower == "smoke") return VfxParticleShape::Smoke;
		if (lower == "ring") return VfxParticleShape::Ring;
		if (lower == "slash") return VfxParticleShape::Slash;
		if (lower == "atlas" || lower == "textureatlas" || lower == "sprite") return VfxParticleShape::TextureAtlas;
		if (lower == "ribbon" || lower == "trail") return VfxParticleShape::Ribbon;
		if (lower == "meshproxy" || lower == "mesh" || lower == "aura") return VfxParticleShape::MeshProxy;
		if (lower == "sourcemesh") return VfxParticleShape::SourceMesh;
		if (lower == "softdisc" || lower == "disc") return VfxParticleShape::SoftDisc;
		return fallback;
	}

	VfxBlendMode ParseBlend(const std::string& value, VfxBlendMode fallback) {
		const std::string lower = Lower(value);
		if (lower == "add" || lower == "additive") return VfxBlendMode::Additive;
		if (lower == "alpha" || lower == "translucent" || lower == "masked") return VfxBlendMode::Alpha;
		if (lower == "premultiplied" || lower == "premul") return VfxBlendMode::Premultiplied;
		return fallback;
	}

	VfxFacingMode ParseFacing(const std::string& value, VfxFacingMode fallback) {
		const std::string lower = Lower(value);
		if (lower == "world" || lower == "worldplane" || lower == "plane") return VfxFacingMode::WorldPlane;
		if (lower == "camera" || lower == "billboard" || lower == "camerabillboard") return VfxFacingMode::CameraBillboard;
		return fallback;
	}

	VfxSortMode ParseSortMode(const std::string& value, VfxSortMode fallback) {
		const std::string lower = Lower(value);
		if (lower.empty()) {
			return fallback;
		}
		if (lower.find("none") != std::string::npos ||
			lower.find("disabled") != std::string::npos ||
			lower == "off") {
			return VfxSortMode::None;
		}
		if (lower.find("customdescending") != std::string::npos ||
			lower.find("agedescending") != std::string::npos ||
			lower.find("normalizedagedescending") != std::string::npos) {
			return VfxSortMode::AgeDescending;
		}
		if (lower.find("customascending") != std::string::npos ||
			lower.find("ageascending") != std::string::npos ||
			lower.find("normalizedage") != std::string::npos ||
			lower == "custom" ||
			lower == "age") {
			return VfxSortMode::AgeAscending;
		}
		if (lower.find("viewdepth") != std::string::npos ||
			lower.find("view_depth") != std::string::npos ||
			lower.find("viewdistance") != std::string::npos ||
			lower.find("backtofront") != std::string::npos ||
			lower == "depth") {
			return VfxSortMode::DepthBackToFront;
		}
		return fallback;
	}

	void AddUnique(std::vector<std::string>& values, const std::string& value) {
		if (value.empty()) {
			return;
		}
		if (std::find(values.begin(), values.end(), value) == values.end()) {
			values.push_back(value);
		}
	}

	std::string ExtractQuotedPath(const std::string& line) {
		const size_t quote0 = line.find('\'');
		const size_t quote1 = quote0 == std::string::npos ? std::string::npos : line.find('\'', quote0 + 1);
		if (quote0 != std::string::npos && quote1 != std::string::npos && quote1 > quote0 + 1) {
			return line.substr(quote0 + 1, quote1 - quote0 - 1);
		}
		const size_t dq0 = line.find('"');
		const size_t dq1 = dq0 == std::string::npos ? std::string::npos : line.find('"', dq0 + 1);
		if (dq0 != std::string::npos && dq1 != std::string::npos && dq1 > dq0 + 1) {
			return line.substr(dq0 + 1, dq1 - dq0 - 1);
		}
		return {};
	}

	std::string ExtractPropertyValue(const std::string& line) {
		const size_t equals = line.find('=');
		if (equals == std::string::npos) {
			return {};
		}
		return Trim(line.substr(equals + 1));
	}

	// Source bindings are intentionally strict: malformed/newer channel payloads
	// must not silently enable fallback template dimensions or schedules.
	bool ReadSourceParticleKey(VfxEmitterDesc& e, const std::string& key, const std::string& value) {
		auto& p=e.sourceParticle;
		// The source limit is measured in LUT entries (not scalar tokens).
		// Each entry is time + 2 sprite components or time + 3 mesh components.
		const size_t maxTokens=key=="sourceparticlemeshcurve"?4096u*4u:
			key=="sourceparticlespritecurve"?4096u*3u:7u;
		if(value.size()>maxTokens*64u) return false;
		const auto tokens=SplitTokens(value);
		if(tokens.empty() || tokens.size()>maxTokens) return false;
		std::vector<float> data(tokens.size());
		for(size_t i=0;i<tokens.size();++i) {
			const auto& s=tokens[i];
			const auto end=s.data()+s.size();
			const auto r=std::from_chars(s.data(),end,data[i]);
			if(r.ec!=std::errc() || r.ptr!=end || !std::isfinite(data[i])) return false;
		}
		if(key=="sourceparticlesprite" || key=="sourceparticlemesh") {
			const bool mesh=key=="sourceparticlemesh";
			if(p.spriteSize || p.meshScale || data.size()!=(mesh?7:5) || (data[0]!=0 && data[0]!=1)) return false;
			p.uniformRandom=data[0]!=0;
			if(mesh) {p.meshA={data[1],data[2],data[3]}; p.meshB={data[4],data[5],data[6]}; p.meshScale=true;}
			else {p.spriteA={data[1],data[2]}; p.spriteB={data[3],data[4]}; p.spriteSize=true;}
			return true;
		}
		if(key=="sourceparticleupdate") {
			if(data.size()!=6 || (!p.spriteSize && !p.meshScale)) return false;
			p.updateRandomA={data[0],data[1],data[2]}; p.updateRandomB={data[3],data[4],data[5]};
			return true;
		}
		if(key=="sourceparticlespritecurve" || key=="sourceparticlemeshcurve") {
			const bool mesh=key=="sourceparticlemeshcurve";
			const size_t stride=mesh?4:3;
			if(mesh?!p.meshScale:!p.spriteSize) return false;
			if(data.size()%stride!=0 || (mesh?!p.meshScaleOverLife.Empty():!p.spriteScaleOverLife.Empty())) return false;
			for(size_t i=0;i<data.size();i+=stride) {
				const auto t=data[i];
				if(t<0 || t>1 || (i && t<=data[i-stride])) return false;
				if(mesh) p.meshScaleOverLife.keys.push_back({t,{data[i+1],data[i+2],data[i+3],1}});
				else p.spriteScaleOverLife.keys.push_back({t,{data[i+1],data[i+2]}});
			}
			return true;
		}
		if(key=="sourceparticleemission") {
			if(data.size()!=4 || p.emission || (data[0]!=0 && data[0]!=1) ||
				data[1]<0 || data[1]>4096 || data[1]!=std::floor(data[1]) || data[2]<0 || data[3]<0 ||
				(data[0]!=0 && data[3]<=0)) return false;
			p.emission=true; p.infinite=data[0]!=0; e.burstCount=static_cast<int>(data[1]);
			e.spawnRate=data[2]; e.duration=data[3]; return true;
		}
		if(key=="sourceparticlelifetime") {
			if(data.size()!=2 || p.lifetime || data[0]<=0 || data[1]<data[0]) return false;
			p.lifetime=true; e.lifetimeMin=data[0]; e.lifetimeMax=data[1]; return true;
		}
		return false;
	}

	void ApplyDxVfxKey(VfxSystemDesc& system, VfxEmitterDesc* emitter, const std::string& key, const std::string& value, VfxImportReport* report) {
		const std::string lowerKey = Lower(Trim(key));
		const std::string trimmed = Trim(value);
		float f0 = 0.0f;
		float f1 = 0.0f;
		int i = 0;
		bool b = false;
		if (!emitter) {
			if (lowerKey == "duration" && ParseFloat(trimmed, f0)) {
				system.duration = (std::max)(0.0f, f0);
			}
			return;
		}
		if (lowerKey == "renderer" || lowerKey == "shape") {
			emitter->shape = ParseShape(trimmed, emitter->shape);
		}
		else if (lowerKey == "blend") {
			emitter->material.blendMode = ParseBlend(trimmed, emitter->material.blendMode);
		}
		else if (lowerKey == "facing") {
			emitter->facingMode = ParseFacing(trimmed, emitter->facingMode);
		}
		else if (lowerKey == "sort" || lowerKey == "sortmode" || lowerKey == "sorting") {
			emitter->sortMode = ParseSortMode(trimmed, emitter->sortMode);
		}
		else if (lowerKey == "texture") {
			emitter->material.texturePath = trimmed;
		}
		else if (lowerKey == "sourcematerial") {
			emitter->material.name = trimmed; // Provenance; NOT the executable UE shader.
		}
		else if (lowerKey == "renderenabled") {
			if (!ParseBool(trimmed,emitter->renderEnabled)) {
				emitter->renderEnabled=false;
				if (report) report->warnings.push_back("Invalid renderEnabled on "+emitter->name+"; layer disabled.");
			}
		}
		else if (lowerKey == "sourcerenderer") emitter->sourceRenderer=trimmed;
		else if (lowerKey == "sourcematerialcoverage") emitter->sourceMaterialCoverage=trimmed;
		else if (lowerKey == "sourcecolorcoverage") emitter->sourceColorCoverage=trimmed;
		else if (lowerKey == "sourcealphacutoff" && ParseFloat(trimmed, f0) && std::isfinite(f0))
			emitter->material.sourceAlphaCutoff=std::clamp(f0,0.0f,1.0f);
		else if (lowerKey == "sourcemeshslot") emitter->sourceMeshSlots.push_back(trimmed);
		else if (lowerKey == "sourcemeshmaterialslot") emitter->sourceMeshMaterialSlots.push_back(trimmed);
		else if (lowerKey == "noisetexture" || lowerKey == "noise") {
			emitter->material.noiseTexturePath = trimmed;
		}
		else if (lowerKey == "normaltexture" || lowerKey == "normal") {
			emitter->material.normalTexturePath = trimmed;
		}
		else if (lowerKey == "flowtexture" || lowerKey == "reacttexture" || lowerKey == "flow" || lowerKey == "react") {
			emitter->material.flowTexturePath = trimmed;
		}
		else if (lowerKey == "atlas") {
			const std::vector<std::string> tokens = SplitTokens(trimmed);
			if (tokens.size() >= 3) {
				ParseInt(tokens[0], emitter->material.atlasColumns);
				ParseInt(tokens[1], emitter->material.atlasRows);
				ParseInt(tokens[2], emitter->material.atlasIndex);
			}
		}
		else if (lowerKey == "burst" && !emitter->sourceParticle.emission && ParseInt(trimmed, i)) {
			emitter->burstCount = (std::max)(0, (std::min)(i, 4096));
		}
		else if (lowerKey == "spawnrate" && !emitter->sourceParticle.emission && ParseFloat(trimmed, f0)) {
			emitter->spawnRate = (std::max)(0.0f, f0);
		}
		else if (lowerKey == "duration" && !emitter->sourceParticle.emission && ParseFloat(trimmed, f0)) {
			emitter->duration = (std::max)(0.0f, f0);
		}
		else if (lowerKey == "lifetime" && !emitter->sourceParticle.lifetime && ParseFloatRange(trimmed, f0, f1)) {
			emitter->lifetimeMin = (std::max)(0.01f, f0);
			emitter->lifetimeMax = (std::max)(emitter->lifetimeMin, f1);
		}
		else if ((lowerKey == "velocity" || lowerKey == "speed") && ParseFloatRange(trimmed, f0, f1)) {
			emitter->velocityMin = f0;
			emitter->velocityMax = f1;
		}
		else if ((lowerKey == "velocitycone" || lowerKey == "conedeg") && ParseFloat(trimmed, f0)) {
			emitter->velocityConeDeg = (std::max)(0.0f, (std::min)(f0, 180.0f));
		}
		else if (lowerKey == "gravity" && ParseFloat(trimmed, f0)) {
			emitter->gravity = f0;
		}
		else if ((lowerKey == "drag" || lowerKey == "damping") && ParseFloat(trimmed, f0)) {
			emitter->drag = (std::max)(0.0f, f0);
		}
		else if (lowerKey == "size" && ParseFloatRange(trimmed, f0, f1)) {
			emitter->startSize = (std::max)(0.0f, f0);
			emitter->endSize = (std::max)(0.0f, f1);
		}
		else if (lowerKey == "aspect" && ParseFloat(trimmed, f0)) {
			emitter->aspectRatio = (std::max)(0.05f, f0);
		}
		else if ((lowerKey == "ribbonsegments" || lowerKey == "segments") && ParseInt(trimmed, i)) {
			emitter->ribbonSegments = (std::max)(1, (std::min)(i, 64));
		}
		else if ((lowerKey == "ribbonlength" || lowerKey == "trailength" || lowerKey == "traillength") && ParseFloat(trimmed, f0)) {
			emitter->ribbonLength = (std::max)(0.0f, f0);
		}
		else if ((lowerKey == "ribbontaper" || lowerKey == "trailtaper") && ParseFloat(trimmed, f0)) {
			emitter->ribbonTaper = (std::max)(0.0f, (std::min)(f0, 1.0f));
		}
		else if ((lowerKey == "ribbonarc" || lowerKey == "trailarc" || lowerKey == "beamarc") && ParseFloat(trimmed, f0)) {
			emitter->ribbonArc = (std::max)(0.0f, (std::min)(f0, 1.0f));
		}
		else if ((lowerKey == "ribbonnoise" || lowerKey == "trailnoise" || lowerKey == "beamnoise") && ParseFloat(trimmed, f0)) {
			emitter->ribbonNoise = (std::max)(0.0f, (std::min)(f0, 1.0f));
		}
		else if ((lowerKey == "ribbonuvscale" || lowerKey == "trailuvscale" || lowerKey == "beamuvscale") && ParseFloat(trimmed, f0)) {
			emitter->ribbonUvScale = (std::max)(0.05f, (std::min)(f0, 16.0f));
		}
		else if ((lowerKey == "beammode" || lowerKey == "beam" || lowerKey == "usebeam") && ParseBool(trimmed, b)) {
			emitter->beamMode = b;
		}
		else if ((lowerKey == "beamlength" || lowerKey == "beamdistance" || lowerKey == "endpointdistance") && ParseFloat(trimmed, f0)) {
			emitter->beamLength = (std::max)(0.0f, f0);
		}
		else if ((lowerKey == "beamtangent" || lowerKey == "beamtangentstrength" || lowerKey == "endpointtangent") && ParseFloat(trimmed, f0)) {
			emitter->beamTangentStrength = (std::max)(0.0f, (std::min)(f0, 2.0f));
		}
		else if ((lowerKey == "beamjitter" || lowerKey == "beamendpointjitter" || lowerKey == "endpointjitter") && ParseFloat(trimmed, f0)) {
			emitter->beamEndpointJitter = (std::max)(0.0f, (std::min)(f0, 2.0f));
		}
		else if (lowerKey == "mesh" || lowerKey == "meshpath" || lowerKey == "staticmesh") {
			emitter->meshPath = trimmed;
			if (!emitter->meshPath.empty() && emitter->shape != VfxParticleShape::SourceMesh) {
				emitter->shape = VfxParticleShape::MeshProxy;
			}
		}
		else if ((lowerKey == "meshscale" || lowerKey == "staticmeshscale") && ParseFloat(trimmed, f0)) {
			emitter->meshScale = (std::max)(0.05f, (std::min)(f0, 16.0f));
		}
		else if ((lowerKey == "meshspin" || lowerKey == "staticmeshspin") && ParseFloat(trimmed, f0)) {
			emitter->meshSpin = f0;
		}
		else if ((lowerKey == "meshrandomyaw" || lowerKey == "randomyaw") && ParseBool(trimmed, b)) {
			emitter->meshRandomYaw = b;
		}
		else if ((lowerKey == "atlasframecount" || lowerKey == "framecount" || lowerKey == "flipbookframes") && ParseInt(trimmed, i)) {
			emitter->atlasFrameCount = (std::max)(1, (std::min)(i, 256));
		}
		else if ((lowerKey == "flipbookfps" || lowerKey == "subuvfps") && ParseFloat(trimmed, f0)) {
			emitter->flipbookFps = (std::max)(0.0f, f0);
		}
		else if ((lowerKey == "flipbookrandomstart" || lowerKey == "randomstartframe") && ParseBool(trimmed, b)) {
			emitter->flipbookRandomStart = b;
		}
		else if (lowerKey == "angularvelocity" && ParseFloat(trimmed, f0)) {
			emitter->angularVelocity = f0;
		}
		else if ((lowerKey == "offset" || lowerKey == "localoffset") && ParseFloat3(trimmed, emitter->localOffset)) {
		}
		else if ((lowerKey == "jitter" || lowerKey == "localjitter") && ParseFloat3(trimmed, emitter->localJitter)) {
		}
		else if ((lowerKey == "moduleflags" || lowerKey == "modules") && ParseInt(trimmed, i)) {
			emitter->moduleFlags = static_cast<uint32_t>((std::max)(0, i));
		}
		else if ((lowerKey == "curlnoise" || lowerKey == "curlnoisemodule") && ParseFloatRange(trimmed, f0, f1)) {
			emitter->moduleFlags |= VfxEmitterModule_CurlNoise;
			emitter->curlNoiseStrength = (std::max)(0.0f, f0);
			emitter->curlNoiseFrequency = (std::max)(0.05f, f1);
		}
		else if (lowerKey == "curlnoisestrength" && ParseFloat(trimmed, f0)) {
			emitter->moduleFlags |= VfxEmitterModule_CurlNoise;
			emitter->curlNoiseStrength = (std::max)(0.0f, f0);
		}
		else if (lowerKey == "curlnoisefrequency" && ParseFloat(trimmed, f0)) {
			emitter->moduleFlags |= VfxEmitterModule_CurlNoise;
			emitter->curlNoiseFrequency = (std::max)(0.05f, f0);
		}
		else if ((lowerKey == "vortex" || lowerKey == "vortexforce") && ParseFloatRange(trimmed, f0, f1)) {
			emitter->moduleFlags |= VfxEmitterModule_Vortex;
			emitter->vortexStrength = f0;
			emitter->vortexRadius = (std::max)(0.05f, f1);
		}
		else if (lowerKey == "vortexstrength" && ParseFloat(trimmed, f0)) {
			emitter->moduleFlags |= VfxEmitterModule_Vortex;
			emitter->vortexStrength = f0;
		}
		else if (lowerKey == "vortexradius" && ParseFloat(trimmed, f0)) {
			emitter->moduleFlags |= VfxEmitterModule_Vortex;
			emitter->vortexRadius = (std::max)(0.05f, f0);
		}
		else if ((lowerKey == "orbit" || lowerKey == "orbitstrength") && ParseFloat(trimmed, f0)) {
			emitter->moduleFlags |= VfxEmitterModule_Orbit;
			emitter->orbitStrength = f0;
		}
		else if ((lowerKey == "dynamicmaterial" || lowerKey == "dynamicmaterialscale") && ParseFloat(trimmed, f0)) {
			emitter->moduleFlags |= VfxEmitterModule_DynamicMaterial;
			emitter->dynamicMaterialScale = (std::max)(0.05f, f0);
		}
		else if (lowerKey == "emissive" && ParseFloat(trimmed, f0)) {
			emitter->material.emissive = (std::max)(0.0f, f0);
		}
		else if (lowerKey == "bloom" && ParseFloat(trimmed, f0)) {
			emitter->material.bloomScale = (std::max)(0.0f, f0);
		}
		else if (lowerKey == "softness" && ParseFloat(trimmed, f0)) {
			emitter->material.softness = (std::max)(0.05f, f0);
		}
		else if ((lowerKey == "depthfade" || lowerKey == "softparticle" || lowerKey == "softparticles") && ParseFloat(trimmed, f0)) {
			emitter->material.depthFade = (std::max)(0.0f, f0);
		}
		else if (lowerKey == "noisescale" && ParseFloat(trimmed, f0)) {
			emitter->material.noiseScale = (std::max)(0.01f, f0);
		}
		else if ((lowerKey == "dissolve" || lowerKey == "dissolvestrength") && ParseFloat(trimmed, f0)) {
			emitter->material.dissolveStrength = (std::max)(0.0f, (std::min)(f0, 1.0f));
		}
		else if ((lowerKey == "distortion" || lowerKey == "distortionstrength") && ParseFloat(trimmed, f0)) {
			emitter->material.distortionStrength = (std::max)(0.0f, (std::min)(f0, 1.0f));
		}
		else if ((lowerKey == "uvscroll" || lowerKey == "scroll") && ParseFloatRange(trimmed, f0, f1)) {
			emitter->material.uvScroll = { f0, f1 };
		}
		else if ((lowerKey == "materialflags" || lowerKey == "flags") && ParseInt(trimmed, i)) {
			emitter->material.materialFlags = static_cast<uint32_t>((std::max)(0, i));
		}
		else if (lowerKey == "sizeoverlife") {
			if (!ParseFloatCurve(trimmed, emitter->sizeOverLife) && report) {
				report->warnings.push_back("Failed to parse sizeOverLife: " + trimmed);
			}
		}
		else if (lowerKey == "coloroverlife") {
			if (!ParseColorCurve(trimmed, emitter->colorOverLife) && report) {
				report->warnings.push_back("Failed to parse colorOverLife: " + trimmed);
			}
		}
		else if (lowerKey == "emissiveoverlife" || lowerKey == "bloomoverlife") {
			if (!ParseFloatCurve(trimmed, emitter->emissiveOverLife) && report) {
				report->warnings.push_back("Failed to parse emissiveOverLife: " + trimmed);
			}
		}
		else if (lowerKey == "dissolveoverlife") {
			if (!ParseFloatCurve(trimmed, emitter->dissolveOverLife) && report) {
				report->warnings.push_back("Failed to parse dissolveOverLife: " + trimmed);
			}
		}
		else if (lowerKey == "distortionoverlife") {
			if (!ParseFloatCurve(trimmed, emitter->distortionOverLife) && report) {
				report->warnings.push_back("Failed to parse distortionOverLife: " + trimmed);
			}
		}
		else if (lowerKey == "uvscrolloverlife" || lowerKey == "uvscrollcurve") {
			if (!ParseVector2Curve(trimmed, emitter->uvScrollOverLife) && report) {
				report->warnings.push_back("Failed to parse uvScrollOverLife: " + trimmed);
			}
		}
	}

	bool HasEmitterLikeName(const std::string& line) {
		return ContainsNoCase(line, "NiagaraEmitter") ||
			ContainsNoCase(line, "Emitter") ||
			ContainsNoCase(line, "SpriteRenderer") ||
			ContainsNoCase(line, "RibbonRenderer") ||
			ContainsNoCase(line, "MeshRenderer");
	}

	VfxEmitterDesc MakeFallbackEmitterFromT3D(const VfxImportReport& report) {
		VfxEmitterDesc emitter = {};
		emitter.name = "Imported_T3D_Fallback";
		emitter.burstCount = report.emitterCount > 0 ? 24 : 12;
		emitter.lifetimeMin = 0.22f;
		emitter.lifetimeMax = 0.55f;
		emitter.velocityMin = 0.8f;
		emitter.velocityMax = 3.2f;
		emitter.velocityConeDeg = 42.0f;
		emitter.gravity = -1.4f;
		emitter.drag = 2.8f;
		emitter.startSize = 0.08f;
		emitter.endSize = 0.0f;
		emitter.shape = VfxParticleShape::TextureAtlas;
		emitter.material.atlasIndex = 2;
		emitter.material.blendMode = VfxBlendMode::Additive;
		emitter.material.texturePath = report.textureRefs.empty() ? "Res/Effects/vfx_atlas_kenney_4x4.png" : report.textureRefs.front();
		emitter.colorOverLife.keys = {
			{ 0.0f, { 1.0f, 0.78f, 0.30f, 1.0f } },
			{ 0.45f, { 0.9f, 0.28f, 0.10f, 0.7f } },
			{ 1.0f, { 0.05f, 0.02f, 0.0f, 0.0f } }
		};
		emitter.sizeOverLife.keys = {
			{ 0.0f, emitter.startSize },
			{ 1.0f, emitter.endSize }
		};
		return emitter;
	}

	enum class ImportedNiagaraElement {
		Basic,
		Fire,
		Electric,
		Mystic,
		Ice,
		Water,
		Rock,
		Wind,
		Dark
	};

	enum class ImportedNiagaraKind {
		Unknown,
		SlashTrail,
		Sword,
		Aura
	};

	struct ImportedNiagaraPalette {
		XMFLOAT4 hot = { 1.0f, 0.76f, 0.24f, 1.0f };
		XMFLOAT4 mid = { 1.0f, 0.26f, 0.06f, 0.64f };
		XMFLOAT4 tail = { 0.10f, 0.02f, 0.00f, 0.0f };
		XMFLOAT4 smoke = { 0.20f, 0.13f, 0.08f, 0.18f };
		const char* ribbonTexture = "Res/Effects/slash/texture/T_slash_Ribbon.PNG";
		const char* spriteTexture = "Res/Effects/slash/texture/T_Fire_M_BW.PNG";
		const char* smokeTexture = "Res/Effects/slash/texture/T_Cloud_M.PNG";
		const char* sparkTexture = "Res/Effects/slash/texture/T_Spark_M.PNG";
		int atlasColumns = 1;
		int atlasRows = 1;
		int atlasFrames = 1;
		float emissive = 2.4f;
		float bloom = 1.1f;
		float gravity = -1.0f;
	};

	ImportedNiagaraElement DetectImportedNiagaraElement(const std::string& text) {
		if (ContainsNoCase(text, "electric")) return ImportedNiagaraElement::Electric;
		if (ContainsNoCase(text, "mystic")) return ImportedNiagaraElement::Mystic;
		if (ContainsNoCase(text, "fire")) return ImportedNiagaraElement::Fire;
		if (ContainsNoCase(text, "ice")) return ImportedNiagaraElement::Ice;
		if (ContainsNoCase(text, "water")) return ImportedNiagaraElement::Water;
		if (ContainsNoCase(text, "rock")) return ImportedNiagaraElement::Rock;
		if (ContainsNoCase(text, "wind")) return ImportedNiagaraElement::Wind;
		if (ContainsNoCase(text, "dark")) return ImportedNiagaraElement::Dark;
		return ImportedNiagaraElement::Basic;
	}

	ImportedNiagaraKind DetectImportedNiagaraKind(const std::string& path) {
		if (ContainsNoCase(path, "slashtrail") || ContainsNoCase(path, "slash_trail")) return ImportedNiagaraKind::SlashTrail;
		if (ContainsNoCase(path, "sword")) return ImportedNiagaraKind::Sword;
		if (ContainsNoCase(path, "aura")) return ImportedNiagaraKind::Aura;
		return ImportedNiagaraKind::Unknown;
	}

	struct SlashTextureClassification {
		bool flipbook = false;
		bool ribbonStrip = false;
		bool normal = false;
		bool noise = false;
		bool flow = false;
		bool sparkMask = false;
		bool smokeMask = false;
		int atlasColumns = 1;
		int atlasRows = 1;
		int atlasFrames = 1;
	};

	struct TextureDimensionInfo {
		int width = 0;
		int height = 0;
		bool png = false;
	};

	uint32_t ReadBigEndian32(const unsigned char* bytes) {
		return (static_cast<uint32_t>(bytes[0]) << 24) |
			(static_cast<uint32_t>(bytes[1]) << 16) |
			(static_cast<uint32_t>(bytes[2]) << 8) |
			static_cast<uint32_t>(bytes[3]);
	}

	bool TryReadPngDimensions(const std::string& path, TextureDimensionInfo& outInfo) {
		outInfo = {};
		if (path.empty()) {
			return false;
		}
		std::ifstream file(path, std::ios::binary);
		if (!file.is_open()) {
			return false;
		}
		unsigned char header[24] = {};
		file.read(reinterpret_cast<char*>(header), sizeof(header));
		if (file.gcount() < static_cast<std::streamsize>(sizeof(header))) {
			return false;
		}
		static constexpr unsigned char kPngSignature[8] = { 137, 80, 78, 71, 13, 10, 26, 10 };
		if (std::memcmp(header, kPngSignature, sizeof(kPngSignature)) != 0) {
			return false;
		}
		if (header[12] != 'I' || header[13] != 'H' || header[14] != 'D' || header[15] != 'R') {
			return false;
		}
		outInfo.width = static_cast<int>(ReadBigEndian32(header + 16));
		outInfo.height = static_cast<int>(ReadBigEndian32(header + 20));
		outInfo.png = outInfo.width > 0 && outInfo.height > 0;
		return outInfo.png;
	}

	bool ApplyAtlasGridFromName(const std::string& lower, int columns, int rows, SlashTextureClassification& usage) {
		if (columns <= 1 || rows <= 1) {
			return false;
		}
		std::ostringstream token;
		token << columns << "x" << rows;
		if (lower.find(token.str()) == std::string::npos) {
			return false;
		}
		usage.flipbook = true;
		usage.atlasColumns = columns;
		usage.atlasRows = rows;
		usage.atlasFrames = columns * rows;
		return true;
	}

	SlashTextureClassification ClassifySlashTexturePath(const std::string& path) {
		const std::string lower = Lower(path);
		SlashTextureClassification usage = {};
		if (ApplyAtlasGridFromName(lower, 8, 8, usage) ||
			ApplyAtlasGridFromName(lower, 4, 4, usage) ||
			ApplyAtlasGridFromName(lower, 2, 2, usage)) {
			return usage;
		}
		if (lower.find("oilfire_01_4k") != std::string::npos || lower.find("oilfire_8x8") != std::string::npos) {
			usage.flipbook = true;
			usage.atlasColumns = 8;
			usage.atlasRows = 8;
			usage.atlasFrames = 64;
			return usage;
		}
		if (lower.find("electric_4x4") != std::string::npos) {
			usage.flipbook = true;
			usage.atlasColumns = 4;
			usage.atlasRows = 4;
			usage.atlasFrames = 16;
			return usage;
		}
		if (lower.find("rock2x2") != std::string::npos) {
			usage.flipbook = true;
			usage.atlasColumns = 2;
			usage.atlasRows = 2;
			usage.atlasFrames = 4;
			return usage;
		}
		if (lower.find("slash_ribbon") != std::string::npos || lower.find("sw_google_3_rect") != std::string::npos || lower.find("sw_rect") != std::string::npos) {
			usage.ribbonStrip = true;
		}
		if (lower.find("_nrm") != std::string::npos || lower.find("normal") != std::string::npos) {
			usage.normal = true;
		}
		if (lower.find("noise") != std::string::npos || lower.find("voronoi") != std::string::npos || lower.find("cloud") != std::string::npos ||
			lower.find("fn_") != std::string::npos || lower.find("fractal") != std::string::npos || lower.find("tiled_subs") != std::string::npos) {
			usage.noise = true;
		}
		if (lower.find("flow") != std::string::npos || lower.find("react") != std::string::npos || lower.find("raindrop_normal") != std::string::npos ||
			lower.find("splash_nrm") != std::string::npos) {
			usage.flow = true;
		}
		if (lower.find("spark") != std::string::npos || lower.find("fire_m_bw") != std::string::npos) {
			usage.sparkMask = true;
		}
		if (lower.find("smokecircle") != std::string::npos || lower.find("smoke") != std::string::npos) {
			usage.smokeMask = true;
		}
		return usage;
	}

	struct ImportedMaterialSemantics {
		std::string ribbonTexture;
		std::string elementTexture;
		std::string sparkTexture;
		std::string smokeTexture;
		std::string auraTexture;
		std::string distortionTexture;
		std::string normalTexture;
		std::string noiseTexture;
		int elementAtlasColumns = 1;
		int elementAtlasRows = 1;
		int elementAtlasFrames = 1;
		bool elementIsFlipbook = false;
		bool hasDistortionMaterial = false;
		bool hasDynamicMaterial = false;
	};

	std::string SlashTexturePathForElement(ImportedNiagaraElement element) {
		switch (element) {
		case ImportedNiagaraElement::Fire: return "Res/Effects/slash/texture/T_oilFire_01_4k.PNG";
		case ImportedNiagaraElement::Electric: return "Res/Effects/slash/texture/T_Electric_4x4_M.PNG";
		case ImportedNiagaraElement::Ice: return "Res/Effects/slash/texture/T_Ice_01.PNG";
		case ImportedNiagaraElement::Water: return "Res/Effects/slash/texture/T_water.PNG";
		case ImportedNiagaraElement::Rock: return "Res/Effects/slash/texture/T_Rock2x2.PNG";
		case ImportedNiagaraElement::Wind: return "Res/Effects/slash/texture/T_SW_google_3_rect.PNG";
		case ImportedNiagaraElement::Dark: return "Res/Effects/slash/texture/T_Voronoi_Blur_00.PNG";
		case ImportedNiagaraElement::Mystic: return "Res/Effects/slash/texture/T_Galaxy_00.PNG";
		default: return "Res/Effects/slash/texture/T_slash_Ribbon.PNG";
		}
	}

	void ApplyElementAtlasForTexture(const std::string& texturePath, int& columns, int& rows, int& frames, bool& isFlipbook) {
		const SlashTextureClassification usage = ClassifySlashTexturePath(texturePath);
		if (!usage.flipbook) {
			columns = 1;
			rows = 1;
			frames = 1;
			isFlipbook = false;
			return;
		}
		columns = usage.atlasColumns;
		rows = usage.atlasRows;
		frames = usage.atlasFrames;
		isFlipbook = true;
	}

	void AddImportWarning(VfxImportReport* report, const std::string& warning) {
		if (report) {
			if (std::find(report->warnings.begin(), report->warnings.end(), warning) == report->warnings.end()) {
				report->warnings.push_back(warning);
			}
			return;
		}
		printf("[VFX][Import] %s\n", warning.c_str());
	}

	std::string ShortPathForReport(const std::string& path) {
		if (path.empty()) {
			return "<none>";
		}
		return std::filesystem::path(path).filename().string();
	}

	std::string TextureUsageLabel(const SlashTextureClassification& usage) {
		if (usage.flipbook) return "flipbook";
		if (usage.ribbonStrip) return "ribbon";
		if (usage.sparkMask) return "spark-mask";
		if (usage.smokeMask) return "smoke-mask";
		if (usage.normal) return "normal";
		if (usage.flow) return "flow";
		if (usage.noise) return "noise";
		return "base/unknown";
	}

	std::string DescribeTextureUsage(const std::string& path) {
		if (path.empty()) {
			return "none";
		}
		const SlashTextureClassification usage = ClassifySlashTexturePath(path);
		std::ostringstream label;
		label << TextureUsageLabel(usage);
		if (usage.flipbook) {
			label << " " << usage.atlasColumns << "x" << usage.atlasRows
				<< "/" << usage.atlasFrames;
		}
		return label.str();
	}

	std::string DescribeTextureAudit(const std::string& path) {
		std::ostringstream row;
		row << ShortPathForReport(path) << " | usage=" << DescribeTextureUsage(path);
		TextureDimensionInfo dimensions = {};
		if (TryReadPngDimensions(path, dimensions)) {
			row << " | image=" << dimensions.width << "x" << dimensions.height;
			const SlashTextureClassification usage = ClassifySlashTexturePath(path);
			if (usage.flipbook && usage.atlasColumns > 0 && usage.atlasRows > 0) {
				row << " | frame=" << (dimensions.width / usage.atlasColumns)
					<< "x" << (dimensions.height / usage.atlasRows);
				if ((dimensions.width % usage.atlasColumns) != 0 || (dimensions.height % usage.atlasRows) != 0) {
					row << " | warning=atlas grid does not divide image evenly";
				}
			}
		}
		else if (!path.empty()) {
			row << " | image=<not local png or missing>";
		}
		return row.str();
	}

	std::string DescribeEmitterMaterialLayers(const VfxEmitterDesc& emitter) {
		std::ostringstream row;
		row << emitter.name
			<< " | " << VfxParticleShapeName(emitter.shape)
			<< " | blend=" << VfxBlendModeName(emitter.material.blendMode)
			<< " sort=" << VfxSortModeName(emitter.sortMode)
			<< " | main=" << ShortPathForReport(emitter.material.texturePath)
			<< "(" << DescribeTextureUsage(emitter.material.texturePath) << ")";
		if (emitter.shape == VfxParticleShape::TextureAtlas || emitter.atlasFrameCount > 1) {
			row << " | SubUV=" << emitter.material.atlasColumns << "x" << emitter.material.atlasRows
				<< " frames=" << emitter.atlasFrameCount
				<< " fps=" << emitter.flipbookFps;
		}
		row << " | noise=" << ShortPathForReport(emitter.material.noiseTexturePath)
			<< "(" << DescribeTextureUsage(emitter.material.noiseTexturePath) << ")"
			<< " | normal=" << ShortPathForReport(emitter.material.normalTexturePath)
			<< "(" << DescribeTextureUsage(emitter.material.normalTexturePath) << ")"
			<< " | flow=" << ShortPathForReport(emitter.material.flowTexturePath)
			<< "(" << DescribeTextureUsage(emitter.material.flowTexturePath) << ")"
			<< " | emissive=" << emitter.material.emissive
			<< " | bloom=" << emitter.material.bloomScale;
		if (!emitter.emissiveOverLife.Empty() || !emitter.dissolveOverLife.Empty() ||
			!emitter.distortionOverLife.Empty() || !emitter.uvScrollOverLife.Empty()) {
			row << " | dyn=";
			row << (!emitter.emissiveOverLife.Empty() ? "E" : "-");
			row << (!emitter.dissolveOverLife.Empty() ? "D" : "-");
			row << (!emitter.distortionOverLife.Empty() ? "X" : "-");
			row << (!emitter.uvScrollOverLife.Empty() ? "U" : "-");
		}
		if (emitter.beamMode || emitter.beamLength > 0.0f) {
			row << " | beam len=" << emitter.beamLength
				<< " tangent=" << emitter.beamTangentStrength
				<< " jitter=" << emitter.beamEndpointJitter;
		}
		if (!emitter.meshPath.empty()) {
			row << " | mesh=" << ShortPathForReport(emitter.meshPath);
			if(!emitter.sourceParticle.meshScale) row << " scale=" << emitter.meshScale;
			row << " spin=" << emitter.meshSpin;
		}
		const auto& p=emitter.sourceParticle;
		if(p.spriteSize) row<<" | native full WH(m)=("<<p.spriteA.x<<','<<p.spriteA.y<<")->("<<p.spriteB.x<<','<<p.spriteB.y<<')';
		if(p.meshScale) row<<" | native GLB scale=("<<p.meshA.x<<','<<p.meshA.y<<','<<p.meshA.z<<")->("<<p.meshB.x<<','<<p.meshB.y<<','<<p.meshB.z<<')';
		return row.str();
	}

	void AppendEmitterMaterialLayerSummaries(const VfxSystemDesc& system, VfxImportReport* report) {
		if (!report) {
			return;
		}
		report->materialLayerSummaries.clear();
		for (const VfxEmitterDesc& emitter : system.emitters) {
			report->materialLayerSummaries.push_back(DescribeEmitterMaterialLayers(emitter));
			const SlashTextureClassification mainUsage = ClassifySlashTexturePath(emitter.material.texturePath);
			if (!emitter.material.texturePath.empty() && (mainUsage.normal || mainUsage.flow || mainUsage.noise)) {
				AddImportWarning(report,
					"Emitter '" + emitter.name + "' main texture looks like " + DescribeTextureUsage(emitter.material.texturePath) +
					"; verify it is not being used as a visible sprite by mistake: " + emitter.material.texturePath);
			}
			const SlashTextureClassification noiseUsage = ClassifySlashTexturePath(emitter.material.noiseTexturePath);
			if (!emitter.material.noiseTexturePath.empty() && (noiseUsage.normal || noiseUsage.flow || noiseUsage.flipbook)) {
				AddImportWarning(report,
					"Emitter '" + emitter.name + "' noise channel has suspicious texture usage " +
					DescribeTextureUsage(emitter.material.noiseTexturePath) + ": " + emitter.material.noiseTexturePath);
			}
			const SlashTextureClassification normalUsage = ClassifySlashTexturePath(emitter.material.normalTexturePath);
			if (!emitter.material.normalTexturePath.empty() && !normalUsage.normal) {
				AddImportWarning(report,
					"Emitter '" + emitter.name + "' normal channel does not look like a normal map: " + emitter.material.normalTexturePath);
			}
			const SlashTextureClassification flowUsage = ClassifySlashTexturePath(emitter.material.flowTexturePath);
			if (!emitter.material.flowTexturePath.empty() && (flowUsage.flipbook || flowUsage.ribbonStrip || flowUsage.sparkMask || flowUsage.smokeMask)) {
				AddImportWarning(report,
					"Emitter '" + emitter.name + "' flow channel has visible sprite/mask texture usage " +
					DescribeTextureUsage(emitter.material.flowTexturePath) + ": " + emitter.material.flowTexturePath);
			}
		}
	}

	void AppendTextureAuditSummaries(const VfxSystemDesc& system, VfxImportReport* report) {
		if (!report) {
			return;
		}
		report->textureAuditSummaries.clear();
		std::vector<std::string> texturePaths = report->textureRefs;
		for (const VfxEmitterDesc& emitter : system.emitters) {
			AddUnique(texturePaths, emitter.material.texturePath);
			AddUnique(texturePaths, emitter.material.noiseTexturePath);
			AddUnique(texturePaths, emitter.material.normalTexturePath);
			AddUnique(texturePaths, emitter.material.flowTexturePath);
		}
		for (const std::string& path : texturePaths) {
			if (path.empty()) {
				continue;
			}
			report->textureAuditSummaries.push_back(DescribeTextureAudit(path));
		}
	}

	size_t CountVfxCurves(const VfxSystemDesc& system) {
		size_t count = 0;
		for (const VfxEmitterDesc& emitter : system.emitters) {
			count += emitter.colorOverLife.Empty() ? 0u : 1u;
			count += emitter.sizeOverLife.Empty() ? 0u : 1u;
			count += emitter.sourceParticle.spriteScaleOverLife.Empty() ? 0u : 1u;
			count += emitter.sourceParticle.meshScaleOverLife.Empty() ? 0u : 1u;
			count += emitter.emissiveOverLife.Empty() ? 0u : 1u;
			count += emitter.dissolveOverLife.Empty() ? 0u : 1u;
			count += emitter.distortionOverLife.Empty() ? 0u : 1u;
			count += emitter.uvScrollOverLife.Empty() ? 0u : 1u;
		}
		return count;
	}

	size_t CountRuntimeEmitters(const VfxSystemDesc& system, bool (*predicate)(const VfxEmitterDesc&)) {
		size_t count = 0;
		for (const VfxEmitterDesc& emitter : system.emitters) {
			count += emitter.renderEnabled && predicate(emitter) ? 1u : 0u;
		}
		return count;
	}

	bool IsRuntimeRibbonEmitter(const VfxEmitterDesc& emitter) {
		return emitter.shape == VfxParticleShape::Ribbon || emitter.ribbonSegments > 1 || emitter.beamMode || emitter.beamLength > 0.0f;
	}

	bool IsRuntimeSpriteEmitter(const VfxEmitterDesc& emitter) {
		return emitter.shape == VfxParticleShape::SoftDisc ||
			emitter.shape == VfxParticleShape::Spark ||
			emitter.shape == VfxParticleShape::Smoke ||
			emitter.shape == VfxParticleShape::Ring ||
			emitter.shape == VfxParticleShape::Slash ||
			emitter.shape == VfxParticleShape::TextureAtlas;
	}

	bool IsRuntimeMeshEmitter(const VfxEmitterDesc& emitter) {
		return emitter.shape == VfxParticleShape::MeshProxy;
	}

	bool HasRuntimeDynamicMaterial(const VfxEmitterDesc& emitter) {
		return (emitter.moduleFlags & VfxEmitterModule_DynamicMaterial) != 0 ||
			emitter.material.materialFlags != 0 ||
			emitter.material.dissolveStrength > 0.0f ||
			emitter.material.distortionStrength > 0.0f ||
			!emitter.emissiveOverLife.Empty() ||
			!emitter.dissolveOverLife.Empty() ||
			!emitter.distortionOverLife.Empty() ||
			!emitter.uvScrollOverLife.Empty();
	}

	bool HasRuntimeSubUv(const VfxEmitterDesc& emitter) {
		return emitter.shape == VfxParticleShape::TextureAtlas && emitter.atlasFrameCount > 1 && emitter.flipbookFps > 0.0f;
	}

	bool HasRuntimeCurlNoise(const VfxEmitterDesc& emitter) {
		return (emitter.moduleFlags & VfxEmitterModule_CurlNoise) != 0;
	}

	bool HasRuntimeVortex(const VfxEmitterDesc& emitter) {
		return (emitter.moduleFlags & VfxEmitterModule_Vortex) != 0;
	}

	bool HasRuntimeSpawnRate(const VfxEmitterDesc& emitter) {
		return emitter.spawnRate > 0.01f;
	}

	bool HasRuntimeSpawnBurst(const VfxEmitterDesc& emitter) {
		return emitter.burstCount > 0;
	}

	std::string MakeCoverageRow(const char* feature, bool requested, size_t implementedCount, const char* supportLevel) {
		std::ostringstream row;
		row << (feature ? feature : "Unknown")
			<< ": requested=" << (requested ? 1 : 0)
			<< " runtime=" << implementedCount
			<< " support=" << (supportLevel ? supportLevel : "unknown");
		return row.str();
	}

	void ApplyTextureClassificationToEmitter(VfxEmitterDesc& emitter, const char* context, VfxImportReport* report = nullptr) {
		const SlashTextureClassification mainUsage = ClassifySlashTexturePath(emitter.material.texturePath);
		if (mainUsage.flipbook) {
			emitter.shape = VfxParticleShape::TextureAtlas;
			emitter.material.atlasColumns = mainUsage.atlasColumns;
			emitter.material.atlasRows = mainUsage.atlasRows;
			emitter.atlasFrameCount = mainUsage.atlasFrames;
			emitter.flipbookFps = emitter.flipbookFps > 0.0f ? emitter.flipbookFps : 30.0f;
			emitter.flipbookRandomStart = true;
		}

		const SlashTextureClassification flowUsage = ClassifySlashTexturePath(emitter.material.flowTexturePath);
		if (flowUsage.flipbook || flowUsage.sparkMask || flowUsage.ribbonStrip) {
			AddImportWarning(report,
				std::string(context ? context : "Slash") + " removed non-flow texture from flow channel: " + emitter.material.flowTexturePath);
			emitter.material.flowTexturePath.clear();
		}
		const SlashTextureClassification normalUsage = ClassifySlashTexturePath(emitter.material.normalTexturePath);
		if (!emitter.material.normalTexturePath.empty() && !normalUsage.normal) {
			AddImportWarning(report,
				std::string(context ? context : "Slash") + " removed non-normal texture from normal channel: " + emitter.material.normalTexturePath);
			emitter.material.normalTexturePath.clear();
		}
		const SlashTextureClassification noiseUsage = ClassifySlashTexturePath(emitter.material.noiseTexturePath);
		if (!emitter.material.noiseTexturePath.empty() && noiseUsage.flipbook) {
			AddImportWarning(report,
				std::string(context ? context : "Slash") + " replaced flipbook texture in noise channel: " + emitter.material.noiseTexturePath);
			emitter.material.noiseTexturePath = "Res/Effects/slash/texture/T_FractalNoise_01_512pix.PNG";
		}
	}

	struct ImportedNiagaraJsonHints {
		bool found = false;
		ImportedNiagaraKind kind = ImportedNiagaraKind::Unknown;
		std::string name;
		std::string kindHint;
		std::string signal;
		std::vector<std::string> materialRefs;
		std::vector<std::string> textureRefs;
		std::vector<std::string> staticMeshRefs;
		std::vector<std::string> niagaraRefs;
		std::vector<std::string> exportWarnings;
		std::vector<std::string> dynamicParameterNames;
		VfxSortMode sortMode = VfxSortMode::DepthBackToFront;
		bool hasRibbonRenderer = false;
		bool hasSpriteRenderer = false;
		bool hasMeshRenderer = false;
		bool hasDynamicMaterialParameters = false;
		bool hasSubUVAnimation = false;
		bool hasBeamModule = false;
		bool hasCurlNoise = false;
		bool hasVortexForce = false;
		bool hasSpawnRate = false;
		bool hasSpawnBurst = false;
		bool hasSortingHint = false;
	};

	void AppendNiagaraRuntimeCoverageSummaries(const ImportedNiagaraJsonHints& hints, const VfxSystemDesc& system, VfxImportReport* report) {
		if (!report || !hints.found) {
			return;
		}
		report->runtimeCoverageSummaries.clear();
		report->runtimeCoverageSummaries.push_back(MakeCoverageRow("Renderer.Ribbon", hints.hasRibbonRenderer, CountRuntimeEmitters(system, IsRuntimeRibbonEmitter), "partial: dxvfx ribbon/beam strip"));
		report->runtimeCoverageSummaries.push_back(MakeCoverageRow("Renderer.Sprite", hints.hasSpriteRenderer, CountRuntimeEmitters(system, IsRuntimeSpriteEmitter), "supported: billboard/subuv sprites"));
		report->runtimeCoverageSummaries.push_back(MakeCoverageRow("Renderer.Mesh", hints.hasMeshRenderer, CountRuntimeEmitters(system, IsRuntimeMeshEmitter), "legacy hint only: no verified mesh and material binding"));
		report->runtimeCoverageSummaries.push_back(MakeCoverageRow("Module.DynamicMaterialParameters", hints.hasDynamicMaterialParameters, CountRuntimeEmitters(system, HasRuntimeDynamicMaterial), "partial: emissive/dissolve/distortion/uv-scroll curves"));
		report->runtimeCoverageSummaries.push_back(MakeCoverageRow("Module.SubUVAnimation", hints.hasSubUVAnimation, CountRuntimeEmitters(system, HasRuntimeSubUv), "supported: texture atlas frame animation"));
		report->runtimeCoverageSummaries.push_back(MakeCoverageRow("Module.CurlNoiseForce", hints.hasCurlNoise, CountRuntimeEmitters(system, HasRuntimeCurlNoise), "partial: CPU curl-like perturbation"));
		report->runtimeCoverageSummaries.push_back(MakeCoverageRow("Module.VortexForce", hints.hasVortexForce, CountRuntimeEmitters(system, HasRuntimeVortex), "partial: CPU vortex/orbit approximation"));
		report->runtimeCoverageSummaries.push_back(MakeCoverageRow("Module.SpawnRate", hints.hasSpawnRate, CountRuntimeEmitters(system, HasRuntimeSpawnRate), "supported: continuous emitter spawn"));
		report->runtimeCoverageSummaries.push_back(MakeCoverageRow("Module.SpawnBurst", hints.hasSpawnBurst, CountRuntimeEmitters(system, HasRuntimeSpawnBurst), "supported: burst spawn"));
		report->runtimeCoverageSummaries.push_back(MakeCoverageRow("Renderer.Sorting", hints.hasSortingHint, CountRuntimeEmitters(system, IsRuntimeSpriteEmitter) + CountRuntimeEmitters(system, IsRuntimeRibbonEmitter), "partial: depth/custom NormalizedAge alpha sort"));
	}

	std::string ExtractJsonStringField(const std::string& text, const char* fieldName) {
		const std::string key = std::string("\"") + (fieldName ? fieldName : "") + "\"";
		const size_t keyPos = text.find(key);
		if (keyPos == std::string::npos) {
			return {};
		}
		const size_t colon = text.find(':', keyPos + key.size());
		if (colon == std::string::npos) {
			return {};
		}
		const size_t quoteBegin = text.find('"', colon + 1);
		if (quoteBegin == std::string::npos) {
			return {};
		}
		std::string value;
		for (size_t i = quoteBegin + 1; i < text.size(); ++i) {
			const char ch = text[i];
			if (ch == '\\' && i + 1 < text.size()) {
				value.push_back(text[i + 1]);
				++i;
				continue;
			}
			if (ch == '"') {
				break;
			}
			value.push_back(ch);
		}
		return value;
	}

	std::vector<std::string> ExtractJsonStringArrayField(const std::string& text, const char* fieldName) {
		std::vector<std::string> values;
		const std::string key = std::string("\"") + (fieldName ? fieldName : "") + "\"";
		const size_t keyPos = text.find(key);
		if (keyPos == std::string::npos) {
			return values;
		}
		const size_t colon = text.find(':', keyPos + key.size());
		const size_t arrayBegin = colon == std::string::npos ? std::string::npos : text.find('[', colon + 1);
		if (arrayBegin == std::string::npos) {
			return values;
		}
		int depth = 0;
		bool inString = false;
		bool escaped = false;
		std::string current;
		for (size_t i = arrayBegin; i < text.size(); ++i) {
			const char ch = text[i];
			if (inString) {
				if (escaped) {
					current.push_back(ch);
					escaped = false;
				}
				else if (ch == '\\') {
					escaped = true;
				}
				else if (ch == '"') {
					values.push_back(current);
					current.clear();
					inString = false;
				}
				else {
					current.push_back(ch);
				}
				continue;
			}
			if (ch == '"') {
				inString = true;
				current.clear();
				continue;
			}
			if (ch == '[') {
				++depth;
			}
			else if (ch == ']') {
				--depth;
				if (depth <= 0) {
					break;
				}
			}
		}
		return values;
	}

	std::vector<std::string> ExtractJsonStringLiterals(const std::string& text) {
		std::vector<std::string> values;
		bool inString = false;
		bool escaped = false;
		std::string current;
		for (char ch : text) {
			if (inString) {
				if (escaped) {
					current.push_back(ch);
					escaped = false;
				}
				else if (ch == '\\') {
					escaped = true;
				}
				else if (ch == '"') {
					values.push_back(current);
					current.clear();
					inString = false;
				}
				else {
					current.push_back(ch);
				}
				continue;
			}
			if (ch == '"') {
				inString = true;
				current.clear();
			}
		}
		return values;
	}

	bool IsLikelyDynamicParameterName(const std::string& value) {
		if (value.empty() || value.size() > 64 ||
			value.find('/') != std::string::npos ||
			value.find('\\') != std::string::npos) {
			return false;
		}
		for (const char* token : {
			"Color", "Tint", "Alpha", "Opacity", "Emissive", "Glow", "Bloom",
			"Dissolve", "Erosion", "Distort", "Refraction", "UV", "Flow",
			"Noise", "Pan", "Scale", "Size", "Offset", "Power", "Intensity",
			"Mask", "SubUV", "Frame", "Time"
		}) {
			if (ContainsNoCase(value, token)) {
				return true;
			}
		}
		return false;
	}

	std::vector<std::string> CollectDynamicParameterNameHints(const std::string& jsonText) {
		std::vector<std::string> names;
		for (const std::string& literal : ExtractJsonStringLiterals(jsonText)) {
			if (IsLikelyDynamicParameterName(literal)) {
				AddUnique(names, literal);
				if (names.size() >= 24) {
					break;
				}
			}
		}
		return names;
	}

	ImportedNiagaraKind DetectImportedNiagaraKindHint(const std::string& hint) {
		if (ContainsNoCase(hint, "aura")) return ImportedNiagaraKind::Aura;
		if (ContainsNoCase(hint, "slash")) return ImportedNiagaraKind::SlashTrail;
		if (ContainsNoCase(hint, "sword") || ContainsNoCase(hint, "weapon")) return ImportedNiagaraKind::Sword;
		return ImportedNiagaraKind::Unknown;
	}

	ImportedNiagaraJsonHints ParseImportedNiagaraJsonHints(const std::string& jsonText) {
		ImportedNiagaraJsonHints hints = {};
		if (jsonText.empty()) {
			return hints;
		}
		hints.found = true;
		hints.name = ExtractJsonStringField(jsonText, "name");
		hints.kindHint = ExtractJsonStringField(jsonText, "kind_hint");
		hints.kind = DetectImportedNiagaraKindHint(hints.kindHint);
		if (hints.kind == ImportedNiagaraKind::Unknown) {
			hints.kind = DetectImportedNiagaraKind(hints.name);
		}
		hints.materialRefs = ExtractJsonStringArrayField(jsonText, "materials");
		hints.textureRefs = ExtractJsonStringArrayField(jsonText, "textures");
		hints.staticMeshRefs = ExtractJsonStringArrayField(jsonText, "static_meshes");
		hints.niagaraRefs = ExtractJsonStringArrayField(jsonText, "niagara");
		hints.exportWarnings = ExtractJsonStringArrayField(jsonText, "warnings");
		hints.signal = hints.name + " " + hints.kindHint + " " + jsonText;
		hints.hasRibbonRenderer = ContainsNoCase(jsonText, "RibbonRenderer");
		hints.hasSpriteRenderer = ContainsNoCase(jsonText, "SpriteRenderer");
		// A system dependency (and in particular an empty static_meshes array) is not a renderer.
		hints.hasMeshRenderer = ContainsNoCase(jsonText, "NiagaraMeshRendererProperties");
		hints.hasDynamicMaterialParameters = ContainsNoCase(jsonText, "DynamicMaterialParameters");
		if (hints.hasDynamicMaterialParameters) {
			hints.dynamicParameterNames = CollectDynamicParameterNameHints(jsonText);
		}
		hints.hasSubUVAnimation = ContainsNoCase(jsonText, "SubUVAnimation") || ContainsNoCase(jsonText, "SubUV");
		hints.hasBeamModule =
			ContainsNoCase(jsonText, "BeamEmitter") ||
			ContainsNoCase(jsonText, "BeamWidth") ||
			ContainsNoCase(jsonText, "BeamTarget") ||
			ContainsNoCase(jsonText, "BeamTangent") ||
			ContainsNoCase(jsonText, "Beam");
		hints.hasCurlNoise = ContainsNoCase(jsonText, "CurlNoiseForce") || ContainsNoCase(jsonText, "TilingCurl");
		hints.hasVortexForce = ContainsNoCase(jsonText, "VortexForce");
		hints.hasSpawnRate = ContainsNoCase(jsonText, "SpawnRate");
		hints.hasSpawnBurst = ContainsNoCase(jsonText, "SpawnBurst");
		hints.hasSortingHint = ContainsNoCase(jsonText, "SortMode") ||
			ContainsNoCase(jsonText, "CustomSortingBinding") ||
			ContainsNoCase(jsonText, "SortBinding") ||
			ContainsNoCase(jsonText, "NormalizedAge");
		if (hints.hasSortingHint) {
			hints.sortMode = ParseSortMode(jsonText, VfxSortMode::DepthBackToFront);
		}
		return hints;
	}

	std::string LeafNameFromUnrealPath(const std::string& unrealPath) {
		const size_t slash = unrealPath.find_last_of("/\\");
		const size_t begin = slash == std::string::npos ? 0 : slash + 1;
		const size_t dot = unrealPath.find('.', begin);
		return unrealPath.substr(begin, dot == std::string::npos ? std::string::npos : dot - begin);
	}

	std::string ToProjectAssetPath(const std::filesystem::path& path) {
		std::string text = path.generic_string();
		const size_t resPos = text.find("Res/");
		if (resPos != std::string::npos) {
			return text.substr(resPos);
		}
		return text;
	}

	std::string ResolveSlashMaterialTexture(const std::filesystem::path& slashRoot,
		const std::vector<std::string>& materialRefs,
		std::initializer_list<const char*> preferredTokens,
		std::initializer_list<const char*> suffixes) {
		for (const char* token : preferredTokens) {
			for (const std::string& material : materialRefs) {
				if (!ContainsNoCase(material, token ? token : "")) {
					continue;
				}
				const std::string leaf = LeafNameFromUnrealPath(material);
				for (const char* suffix : suffixes) {
					const std::filesystem::path candidate = slashRoot / "material" / (leaf + (suffix ? suffix : ""));
					if (std::filesystem::exists(candidate)) {
						return ToProjectAssetPath(candidate);
					}
				}
			}
		}
		return {};
	}

	std::string ResolveSlashStaticMeshPath(const std::filesystem::path& slashRoot, const std::vector<std::string>& staticMeshRefs) {
		for (const std::string& meshRef : staticMeshRefs) {
			const std::string leaf = LeafNameFromUnrealPath(meshRef);
			if (leaf.empty()) {
				continue;
			}
			for (const char* extension : { ".glb", ".gltf", ".obj" }) {
				const std::filesystem::path candidate = slashRoot / "mesh" / (leaf + extension);
				if (std::filesystem::exists(candidate)) {
					return ToProjectAssetPath(candidate);
				}
			}
		}
		return {};
	}

	ImportedMaterialSemantics BuildImportedMaterialSemantics(
		const std::filesystem::path& slashRoot,
		const ImportedNiagaraJsonHints& hints,
		ImportedNiagaraElement element,
		ImportedNiagaraKind kind) {
		ImportedMaterialSemantics semantic = {};
		semantic.elementTexture = SlashTexturePathForElement(element);
		semantic.sparkTexture = "Res/Effects/slash/texture/T_Spark_M.PNG";
		semantic.smokeTexture = "Res/Effects/slash/texture/T_SmokeCircle_00_512pix.PNG";
		semantic.noiseTexture = "Res/Effects/slash/texture/T_FractalNoise_01_512pix.PNG";
		ApplyElementAtlasForTexture(semantic.elementTexture,
			semantic.elementAtlasColumns,
			semantic.elementAtlasRows,
			semantic.elementAtlasFrames,
			semantic.elementIsFlipbook);

		const std::string ribbonTexture = ResolveSlashMaterialTexture(slashRoot, hints.materialRefs,
			{ "SlashTrail_Fire", "SlashTrail_ICE", "SlashTrail_Dark", "SlashTrail_Mystic", "SlashTrail_Distort_Wind", "SlashTrail_Distort_2", "SlashTrail_Distort", "SlashTrail_Wind", "SlashTrail_Rock", "SlashTrail", "Helix", "Weapon" },
			{ "_BaseColor.png", "_EditorSphere_BaseColor.png", "_Emissive.png", "_EditorSphere_Emissive.png" });
		if (!ribbonTexture.empty()) {
			semantic.ribbonTexture = ribbonTexture;
		}
		else if (kind == ImportedNiagaraKind::Sword) {
			semantic.ribbonTexture = semantic.elementTexture;
		}

		const std::string sparkTexture = ResolveSlashMaterialTexture(slashRoot, hints.materialRefs,
			{ "Spark", "ElecOrb" },
			{ "_BaseColor.png", "_Emissive.png", "_EditorSphere_Emissive.png" });
		if (!sparkTexture.empty()) {
			semantic.sparkTexture = sparkTexture;
		}

		const std::string smokeTexture = ResolveSlashMaterialTexture(slashRoot, hints.materialRefs,
			{ "smoke", "Smoke" },
			{ "_BaseColor.png", "_Emissive.png" });
		if (!smokeTexture.empty()) {
			semantic.smokeTexture = smokeTexture;
		}

		const std::string auraTexture = ResolveSlashMaterialTexture(slashRoot, hints.materialRefs,
			{ "SW_Aura", "Glow", "Electric", "Water", "OilFire" },
			{ "_Emissive.png", "_BaseColor.png", "_EditorSphere_Emissive.png", "_EditorSphere_BaseColor.png" });
		if (!auraTexture.empty()) {
			semantic.auraTexture = auraTexture;
		}

		const std::string distortionTexture = ResolveSlashMaterialTexture(slashRoot, hints.materialRefs,
			{ "Distort_Wind", "Distort_2", "Distort", "Distortion" },
			{ "_BaseColor.png", "_EditorSphere_BaseColor.png" });
		if (!distortionTexture.empty()) {
			semantic.distortionTexture = distortionTexture;
			semantic.hasDistortionMaterial = true;
		}

		switch (element) {
		case ImportedNiagaraElement::Fire:
			semantic.noiseTexture = "Res/Effects/slash/texture/T_Noise_Fractal_04.PNG";
			semantic.distortionTexture = semantic.hasDistortionMaterial ? semantic.distortionTexture : "Res/Effects/slash/texture/T_FractalNoise_02_512pix.PNG";
			break;
		case ImportedNiagaraElement::Electric:
			semantic.noiseTexture = "Res/Effects/slash/texture/T_Noise_03.PNG";
			semantic.distortionTexture = semantic.hasDistortionMaterial ? semantic.distortionTexture : "Res/Effects/slash/texture/T_Electric_4x4_M.PNG";
			break;
		case ImportedNiagaraElement::Ice:
			semantic.noiseTexture = "Res/Effects/slash/texture/T_microNoiseTiled_06.PNG";
			semantic.normalTexture = "Res/Effects/slash/texture/T_Ice_01_NRM.PNG";
			semantic.distortionTexture = semantic.hasDistortionMaterial ? semantic.distortionTexture : "Res/Effects/slash/texture/T_ice_4.PNG";
			break;
		case ImportedNiagaraElement::Water:
			semantic.noiseTexture = "Res/Effects/slash/texture/T_raindrop_splash.PNG";
			semantic.normalTexture = "Res/Effects/slash/texture/T_water_NRM.PNG";
			semantic.distortionTexture = semantic.hasDistortionMaterial ? semantic.distortionTexture : "Res/Effects/slash/texture/T_raindrop_normal.PNG";
			break;
		case ImportedNiagaraElement::Rock:
			semantic.noiseTexture = "Res/Effects/slash/texture/T_Sand_M_00.PNG";
			semantic.distortionTexture = semantic.hasDistortionMaterial ? semantic.distortionTexture : "Res/Effects/slash/texture/T_FractalNoise_01_512pix.PNG";
			break;
		case ImportedNiagaraElement::Wind:
			semantic.noiseTexture = "Res/Effects/slash/texture/T_blured_noise_00.PNG";
			semantic.distortionTexture = semantic.hasDistortionMaterial ? semantic.distortionTexture : "Res/Effects/slash/texture/T_SW_google_3_rect.PNG";
			break;
		case ImportedNiagaraElement::Dark:
		case ImportedNiagaraElement::Mystic:
			semantic.noiseTexture = "Res/Effects/slash/texture/T_Voronoi_Blur_00.PNG";
			semantic.distortionTexture = semantic.hasDistortionMaterial ? semantic.distortionTexture : "Res/Effects/slash/texture/T_Galaxy_00.PNG";
			break;
		default:
			break;
		}

		semantic.hasDynamicMaterial =
			hints.hasDynamicMaterialParameters ||
			semantic.hasDistortionMaterial ||
			ContainsNoCase(hints.signal, "Dynamic") ||
			ContainsNoCase(hints.signal, "MaterialParameter");
		return semantic;
	}

	const char* ImportedNiagaraKindName(ImportedNiagaraKind kind) {
		switch (kind) {
		case ImportedNiagaraKind::SlashTrail: return "SlashTrail";
		case ImportedNiagaraKind::Sword: return "Sword";
		case ImportedNiagaraKind::Aura: return "Aura";
		default: return "Unknown";
		}
	}

	const char* ImportedNiagaraElementName(ImportedNiagaraElement element) {
		switch (element) {
		case ImportedNiagaraElement::Fire: return "Fire";
		case ImportedNiagaraElement::Electric: return "Electric";
		case ImportedNiagaraElement::Mystic: return "Mystic";
		case ImportedNiagaraElement::Ice: return "Ice";
		case ImportedNiagaraElement::Water: return "Water";
		case ImportedNiagaraElement::Rock: return "Rock";
		case ImportedNiagaraElement::Wind: return "Wind";
		case ImportedNiagaraElement::Dark: return "Dark";
		default: return "Basic";
		}
	}

	ImportedNiagaraPalette MakeImportedNiagaraPalette(ImportedNiagaraElement element) {
		ImportedNiagaraPalette palette = {};
		switch (element) {
		case ImportedNiagaraElement::Electric:
			palette.hot = { 0.72f, 0.94f, 1.0f, 1.0f };
			palette.mid = { 0.20f, 0.58f, 1.0f, 0.72f };
			palette.tail = { 0.02f, 0.12f, 0.30f, 0.0f };
			palette.smoke = { 0.12f, 0.24f, 0.42f, 0.14f };
			palette.ribbonTexture = "Res/Effects/slash/texture/T_slash_Ribbon_01.PNG";
			palette.spriteTexture = "Res/Effects/slash/texture/T_Electric_4x4_M.PNG";
			palette.smokeTexture = "Res/Effects/slash/texture/T_CloudBlur_M.PNG";
			palette.atlasColumns = 4;
			palette.atlasRows = 4;
			palette.atlasFrames = 16;
			palette.emissive = 4.1f;
			palette.bloom = 1.5f;
			palette.gravity = -0.5f;
			break;
		case ImportedNiagaraElement::Mystic:
			palette.hot = { 0.62f, 0.30f, 1.0f, 0.94f };
			palette.mid = { 0.20f, 0.92f, 1.0f, 0.56f };
			palette.tail = { 0.03f, 0.08f, 0.22f, 0.0f };
			palette.smoke = { 0.10f, 0.05f, 0.24f, 0.17f };
			palette.ribbonTexture = "Res/Effects/slash/texture/T_slash_Ribbon.PNG";
			palette.spriteTexture = "Res/Effects/slash/texture/T_Galaxy_00.PNG";
			palette.smokeTexture = "Res/Effects/slash/texture/T_Voronoi_Blur_00.PNG";
			palette.emissive = 3.0f;
			palette.bloom = 1.25f;
			palette.gravity = -1.2f;
			break;
		case ImportedNiagaraElement::Ice:
			palette.hot = { 0.74f, 0.98f, 1.0f, 0.92f };
			palette.mid = { 0.34f, 0.72f, 1.0f, 0.58f };
			palette.tail = { 0.04f, 0.12f, 0.24f, 0.0f };
			palette.smoke = { 0.18f, 0.34f, 0.42f, 0.15f };
			palette.spriteTexture = "Res/Effects/slash/texture/T_Ice_01.PNG";
			palette.emissive = 2.2f;
			palette.bloom = 1.05f;
			break;
		case ImportedNiagaraElement::Water:
			palette.hot = { 0.40f, 0.86f, 1.0f, 0.85f };
			palette.mid = { 0.10f, 0.42f, 0.90f, 0.46f };
			palette.tail = { 0.02f, 0.07f, 0.16f, 0.0f };
			palette.smoke = { 0.08f, 0.22f, 0.32f, 0.12f };
			palette.spriteTexture = "Res/Effects/slash/texture/T_water.PNG";
			palette.smokeTexture = "Res/Effects/slash/texture/T_CloudBlur_M.PNG";
			palette.emissive = 1.7f;
			palette.bloom = 0.9f;
			break;
		case ImportedNiagaraElement::Rock:
			palette.hot = { 1.0f, 0.70f, 0.34f, 0.82f };
			palette.mid = { 0.46f, 0.28f, 0.14f, 0.54f };
			palette.tail = { 0.08f, 0.05f, 0.03f, 0.0f };
			palette.smoke = { 0.22f, 0.18f, 0.13f, 0.24f };
			palette.spriteTexture = "Res/Effects/slash/texture/T_Rock2x2.PNG";
			palette.emissive = 1.45f;
			palette.bloom = 0.7f;
			palette.gravity = -3.0f;
			break;
		case ImportedNiagaraElement::Wind:
			palette.hot = { 0.78f, 1.0f, 0.86f, 0.74f };
			palette.mid = { 0.32f, 0.76f, 0.62f, 0.38f };
			palette.tail = { 0.03f, 0.13f, 0.10f, 0.0f };
			palette.smoke = { 0.12f, 0.26f, 0.18f, 0.12f };
			palette.spriteTexture = "Res/Effects/slash/texture/T_FractalNoise_01_512pix.PNG";
			palette.emissive = 1.8f;
			palette.bloom = 0.8f;
			palette.gravity = -0.4f;
			break;
		case ImportedNiagaraElement::Dark:
			palette.hot = { 0.64f, 0.16f, 1.0f, 0.86f };
			palette.mid = { 0.18f, 0.04f, 0.28f, 0.62f };
			palette.tail = { 0.00f, 0.00f, 0.02f, 0.0f };
			palette.smoke = { 0.04f, 0.02f, 0.08f, 0.28f };
			palette.spriteTexture = "Res/Effects/slash/texture/T_Voronoi_Blur_00.PNG";
			palette.emissive = 2.35f;
			palette.bloom = 1.0f;
			break;
		case ImportedNiagaraElement::Fire:
			palette.hot = { 1.0f, 0.74f, 0.22f, 1.0f };
			palette.mid = { 1.0f, 0.22f, 0.04f, 0.70f };
			palette.tail = { 0.16f, 0.02f, 0.00f, 0.0f };
			palette.smoke = { 0.20f, 0.10f, 0.04f, 0.18f };
			palette.ribbonTexture = "Res/Effects/slash/texture/T_slash_Ribbon.PNG";
			palette.spriteTexture = "Res/Effects/slash/texture/T_oilFire_01_4k.PNG";
			palette.smokeTexture = "Res/Effects/slash/texture/T_SmokeCircle_00_512pix.PNG";
			palette.atlasColumns = 8;
			palette.atlasRows = 8;
			palette.atlasFrames = 64;
			palette.emissive = 4.6f;
			palette.bloom = 1.6f;
			palette.gravity = -0.9f;
			break;
		default:
			palette.hot = { 0.86f, 0.92f, 1.0f, 0.78f };
			palette.mid = { 0.48f, 0.66f, 1.0f, 0.42f };
			palette.tail = { 0.04f, 0.08f, 0.16f, 0.0f };
			palette.spriteTexture = "Res/Effects/slash/texture/T_slash_Ribbon.PNG";
			palette.emissive = 2.0f;
			palette.bloom = 0.9f;
			break;
		}
		return palette;
	}

	VfxColorCurve MakeColorCurve(const XMFLOAT4& hot, const XMFLOAT4& mid, const XMFLOAT4& tail) {
		VfxColorCurve curve = {};
		curve.keys = {
			{ 0.0f, hot },
			{ 0.45f, mid },
			{ 1.0f, tail }
		};
		return curve;
	}

	VfxFloatCurve MakeSizeCurve(float start, float middle, float end) {
		VfxFloatCurve curve = {};
		curve.keys = {
			{ 0.0f, start },
			{ 0.42f, middle },
			{ 1.0f, end }
		};
		return curve;
	}

	VfxVector2Curve MakeUvScrollCurve(const XMFLOAT2& base, VfxParticleShape shape) {
		const float surge = shape == VfxParticleShape::TextureAtlas ? 1.55f :
			(shape == VfxParticleShape::Ribbon ? 1.25f : 0.82f);
		const float settle = shape == VfxParticleShape::Smoke ? 0.38f : 0.62f;
		VfxVector2Curve curve = {};
		curve.keys = {
			{ 0.0f, { base.x * 0.45f, base.y * 0.45f } },
			{ 0.38f, { base.x * surge, base.y * surge } },
			{ 1.0f, { base.x * settle, base.y * settle } }
		};
		return curve;
	}

	void ApplyImportedMaterialLayers(VfxEmitterDesc& emitter, ImportedNiagaraElement element) {
		emitter.material.noiseTexturePath = "Res/Effects/slash/texture/T_FractalNoise_01_512pix.PNG";
		emitter.material.noiseScale = 2.35f;
		emitter.material.dissolveStrength = emitter.shape == VfxParticleShape::Smoke ? 0.32f : 0.54f;
		emitter.material.distortionStrength = (emitter.shape == VfxParticleShape::Ribbon || emitter.shape == VfxParticleShape::MeshProxy) ? 0.42f : 0.20f;
		emitter.material.uvScroll = { 0.18f, -0.12f };

		switch (element) {
		case ImportedNiagaraElement::Electric:
			emitter.material.flowTexturePath = "Res/Effects/slash/texture/T_FractalNoise_02_512pix.PNG";
			emitter.material.normalTexturePath = "Res/Effects/slash/texture/T_FractalNoise_02_512pix.PNG";
			emitter.material.noiseScale = 3.2f;
			emitter.material.dissolveStrength = 0.62f;
			emitter.material.distortionStrength = 0.50f;
			emitter.material.uvScroll = { 0.42f, -0.28f };
			break;
		case ImportedNiagaraElement::Fire:
			emitter.material.flowTexturePath = "Res/Effects/slash/texture/T_FractalNoise_02_512pix.PNG";
			emitter.material.normalTexturePath = "Res/Effects/slash/texture/T_FractalNoise_M_05.PNG";
			emitter.material.noiseTexturePath = "Res/Effects/slash/texture/T_Noise_Fractal_04.PNG";
			emitter.material.noiseScale = 2.7f;
			emitter.material.dissolveStrength = 0.66f;
			emitter.material.distortionStrength = 0.44f;
			emitter.material.uvScroll = { 0.16f, -0.46f };
			break;
		case ImportedNiagaraElement::Ice:
			emitter.material.normalTexturePath = "Res/Effects/slash/texture/T_Ice_01_NRM.PNG";
			emitter.material.noiseTexturePath = "Res/Effects/slash/texture/T_microNoiseTiled_06.PNG";
			emitter.material.flowTexturePath = "Res/Effects/slash/texture/T_ice_4.PNG";
			emitter.material.noiseScale = 2.1f;
			emitter.material.dissolveStrength = 0.46f;
			emitter.material.distortionStrength = 0.34f;
			emitter.material.uvScroll = { 0.08f, -0.12f };
			break;
		case ImportedNiagaraElement::Water:
			emitter.material.normalTexturePath = "Res/Effects/slash/texture/T_water_NRM.PNG";
			emitter.material.flowTexturePath = "Res/Effects/slash/texture/T_raindrop_normal.PNG";
			emitter.material.noiseTexturePath = "Res/Effects/slash/texture/T_raindrop_splash.PNG";
			emitter.material.noiseScale = 2.4f;
			emitter.material.dissolveStrength = 0.42f;
			emitter.material.distortionStrength = 0.64f;
			emitter.material.uvScroll = { 0.22f, 0.15f };
			break;
		case ImportedNiagaraElement::Rock:
			emitter.material.noiseTexturePath = "Res/Effects/slash/texture/T_Sand_M_00.PNG";
			emitter.material.flowTexturePath = "Res/Effects/slash/texture/T_FractalNoise_01_512pix.PNG";
			emitter.material.noiseScale = 1.35f;
			emitter.material.dissolveStrength = 0.36f;
			emitter.material.distortionStrength = 0.12f;
			emitter.material.uvScroll = { 0.04f, -0.02f };
			break;
		case ImportedNiagaraElement::Wind:
			emitter.material.noiseTexturePath = "Res/Effects/slash/texture/T_blured_noise_00.PNG";
			emitter.material.flowTexturePath = "Res/Effects/slash/texture/T_SW_google_3_rect.PNG";
			emitter.material.normalTexturePath = "Res/Effects/slash/texture/T_FractalNoise_02_512pix.PNG";
			emitter.material.noiseScale = 3.0f;
			emitter.material.dissolveStrength = 0.58f;
			emitter.material.distortionStrength = 0.58f;
			emitter.material.uvScroll = { 0.36f, -0.20f };
			break;
		case ImportedNiagaraElement::Dark:
			emitter.material.noiseTexturePath = "Res/Effects/slash/texture/T_Voronoi_Blur_00.PNG";
			emitter.material.flowTexturePath = "Res/Effects/slash/texture/T_Galaxy_00.PNG";
			emitter.material.normalTexturePath = "Res/Effects/slash/texture/T_Noise_03.PNG";
			emitter.material.noiseScale = 2.6f;
			emitter.material.dissolveStrength = 0.72f;
			emitter.material.distortionStrength = 0.46f;
			emitter.material.uvScroll = { -0.14f, -0.24f };
			break;
		case ImportedNiagaraElement::Mystic:
			emitter.material.noiseTexturePath = "Res/Effects/slash/texture/T_Voronoi_Blur_00.PNG";
			emitter.material.flowTexturePath = "Res/Effects/slash/texture/T_Galaxy_00.PNG";
			emitter.material.normalTexturePath = "Res/Effects/slash/texture/T_FractalNoise_02_512pix.PNG";
			emitter.material.noiseScale = 2.8f;
			emitter.material.dissolveStrength = 0.60f;
			emitter.material.distortionStrength = 0.44f;
			emitter.material.uvScroll = { -0.18f, 0.16f };
			break;
		default:
			break;
		}

		if (emitter.shape == VfxParticleShape::Smoke) {
			emitter.material.dissolveStrength *= 0.62f;
			emitter.material.distortionStrength *= 0.45f;
			emitter.material.noiseScale *= 0.72f;
		}
		if (emitter.shape == VfxParticleShape::Spark) {
			emitter.material.dissolveStrength = (std::min)(emitter.material.dissolveStrength * 0.18f, 0.16f);
			emitter.material.distortionStrength = (std::min)(emitter.material.distortionStrength * 0.10f, 0.08f);
			emitter.material.softness = (std::min)(emitter.material.softness, 0.28f);
			emitter.material.noiseScale *= 0.55f;
		}
		if (emitter.shape == VfxParticleShape::MeshProxy) {
			emitter.material.dissolveStrength = (std::max)(emitter.material.dissolveStrength, 0.48f);
			emitter.material.distortionStrength = (std::max)(emitter.material.distortionStrength, 0.50f);
			emitter.material.noiseScale *= 1.18f;
		}
		if (emitter.emissiveOverLife.Empty() && emitter.material.emissive > 0.05f) {
			const float start = emitter.shape == VfxParticleShape::Smoke ? emitter.material.emissive * 0.18f : emitter.material.emissive * 1.55f;
			const float mid = emitter.shape == VfxParticleShape::Spark ? emitter.material.emissive * 1.25f : emitter.material.emissive;
			const float end = emitter.shape == VfxParticleShape::Smoke ? emitter.material.emissive * 0.03f : emitter.material.emissive * 0.08f;
			emitter.emissiveOverLife = MakeSizeCurve(start, mid, end);
		}
		if (emitter.dissolveOverLife.Empty() && emitter.material.dissolveStrength > 0.001f) {
			const float target = emitter.material.dissolveStrength;
			emitter.dissolveOverLife = MakeSizeCurve(target * 0.05f, target * 0.45f, target);
		}
		if (emitter.distortionOverLife.Empty() && emitter.material.distortionStrength > 0.001f) {
			const float target = emitter.material.distortionStrength;
			emitter.distortionOverLife = MakeSizeCurve(target * 0.25f, target, target * 0.18f);
		}
		if (emitter.uvScrollOverLife.Empty() &&
			(std::fabs(emitter.material.uvScroll.x) > 0.0001f || std::fabs(emitter.material.uvScroll.y) > 0.0001f)) {
			emitter.uvScrollOverLife = MakeUvScrollCurve(emitter.material.uvScroll, emitter.shape);
		}
	}

	bool ParseFloatAfterToken(const std::string& text, size_t begin, const char* token, float& outValue) {
		const size_t tokenPos = text.find(token ? token : "", begin);
		if (tokenPos == std::string::npos) {
			return false;
		}
		size_t valueBegin = tokenPos + std::strlen(token ? token : "");
		size_t valueEnd = valueBegin;
		while (valueEnd < text.size()) {
			const char ch = text[valueEnd];
			if ((ch >= '0' && ch <= '9') || ch == '-' || ch == '+' || ch == '.' || ch == 'e' || ch == 'E') {
				++valueEnd;
				continue;
			}
			break;
		}
		if (valueEnd <= valueBegin) {
			return false;
		}
		return ParseFloat(std::string_view(text.data() + valueBegin, valueEnd - valueBegin), outValue);
	}

	void SortAndEnsureCurveEnds(std::vector<VfxFloatKey>& keys) {
		std::sort(keys.begin(), keys.end(), [](const VfxFloatKey& a, const VfxFloatKey& b) {
			return a.time < b.time;
		});
		std::vector<VfxFloatKey> compacted;
		for (const VfxFloatKey& key : keys) {
			if (!compacted.empty() && std::fabs(compacted.back().time - key.time) < 0.0005f) {
				compacted.back() = key;
			}
			else {
				compacted.push_back(key);
			}
		}
		keys = compacted;
		if (keys.empty() || keys.front().time > 0.0005f) {
			keys.insert(keys.begin(), { 0.0f, 0.0f });
		}
		if (keys.back().time < 0.9995f) {
			keys.push_back({ 1.0f, keys.back().value });
		}
	}

	bool ParseUnrealFloatCurveChannel(const std::string& text, int channel, std::vector<VfxFloatKey>& outKeys) {
		outKeys.clear();
		const std::string marker = "FloatCurves(" + std::to_string(channel) + ")";
		const size_t markerPos = text.find(marker);
		if (markerPos == std::string::npos) {
			return false;
		}
		const size_t lineEnd = text.find('\n', markerPos);
		const std::string line = text.substr(markerPos, lineEnd == std::string::npos ? std::string::npos : lineEnd - markerPos);
		size_t pos = 0;
		while ((pos = line.find("(Time=", pos)) != std::string::npos) {
			const size_t keyEnd = line.find(')', pos);
			float time = 0.0f;
			float value = 0.0f;
			if (ParseFloatAfterToken(line, pos, "Time=", time)) {
				const size_t valuePos = line.find("Value=", pos);
				if (valuePos != std::string::npos && (keyEnd == std::string::npos || valuePos < keyEnd)) {
					ParseFloatAfterToken(line, pos, "Value=", value);
				}
				outKeys.push_back({ Clamp01(time), value });
			}
			pos = keyEnd == std::string::npos ? pos + 6 : keyEnd + 1;
		}
		if (outKeys.empty()) {
			return false;
		}
		SortAndEnsureCurveEnds(outKeys);
		return true;
	}

	float EvaluateImportedFloatKeys(const std::vector<VfxFloatKey>& keys, float normalizedTime) {
		if (keys.empty()) {
			return 0.0f;
		}
		const float t = Clamp01(normalizedTime);
		if (t <= keys.front().time) {
			return keys.front().value;
		}
		if (t >= keys.back().time) {
			return keys.back().value;
		}
		for (size_t i = 1; i < keys.size(); ++i) {
			if (t <= keys[i].time) {
				const VfxFloatKey& a = keys[i - 1];
				const VfxFloatKey& b = keys[i];
				const float span = (std::max)(0.0001f, b.time - a.time);
				return Lerp(a.value, b.value, (t - a.time) / span);
			}
		}
		return keys.back().value;
	}

	float CompressImportedColorChannel(float value) {
		if (value <= 1.0f) {
			return (std::max)(0.0f, value);
		}
		return (std::min)(8.0f, 1.0f + std::log2((std::max)(1.0f, value)) * 0.38f);
	}

	bool ParseUnrealLinearColorCurve(const std::string& text, VfxColorCurve& outCurve) {
		if (!ContainsNoCase(text, "CurveLinearColor") && !ContainsNoCase(text, "FloatCurves(")) {
			return false;
		}
		std::vector<VfxFloatKey> r;
		std::vector<VfxFloatKey> g;
		std::vector<VfxFloatKey> b;
		std::vector<VfxFloatKey> a;
		const bool hasR = ParseUnrealFloatCurveChannel(text, 0, r);
		const bool hasG = ParseUnrealFloatCurveChannel(text, 1, g);
		const bool hasB = ParseUnrealFloatCurveChannel(text, 2, b);
		const bool hasA = ParseUnrealFloatCurveChannel(text, 3, a);
		if (!hasR && !hasG && !hasB) {
			return false;
		}
		std::vector<float> times = { 0.0f, 0.18f, 0.45f, 0.72f, 1.0f };
		const auto appendTimes = [&times](const std::vector<VfxFloatKey>& keys) {
			for (const VfxFloatKey& key : keys) {
				times.push_back(Clamp01(key.time));
			}
		};
		appendTimes(r);
		appendTimes(g);
		appendTimes(b);
		appendTimes(a);
		std::sort(times.begin(), times.end());
		times.erase(std::unique(times.begin(), times.end(), [](float lhs, float rhs) {
			return std::fabs(lhs - rhs) < 0.0005f;
		}), times.end());

		outCurve.keys.clear();
		for (float time : times) {
			const float rawR = hasR ? EvaluateImportedFloatKeys(r, time) : 0.0f;
			const float rawG = hasG ? EvaluateImportedFloatKeys(g, time) : 0.0f;
			const float rawB = hasB ? EvaluateImportedFloatKeys(b, time) : 0.0f;
			const float maxRaw = (std::max)(rawR, (std::max)(rawG, rawB));
			float alpha = hasA ? Clamp01(EvaluateImportedFloatKeys(a, time)) : Clamp01(maxRaw > 1.0f ? 1.0f : maxRaw);
			if (!hasA) {
				const float tailFade = Clamp01((1.0f - time) / 0.16f);
				alpha = (std::max)(alpha, 0.24f) * tailFade;
			}
			outCurve.keys.push_back({
				time,
				{
					CompressImportedColorChannel(rawR),
					CompressImportedColorChannel(rawG),
					CompressImportedColorChannel(rawB),
					alpha
				}
			});
		}
		SortCurve(outCurve);
		return !outCurve.keys.empty();
	}

	VfxColorCurve ScaleColorCurve(const VfxColorCurve& curve, float rgbScale, float alphaScale) {
		VfxColorCurve scaled = curve;
		for (VfxColorKey& key : scaled.keys) {
			key.value.x *= rgbScale;
			key.value.y *= rgbScale;
			key.value.z *= rgbScale;
			key.value.w = Clamp01(key.value.w * alphaScale);
		}
		return scaled;
	}

	bool BuildColorCurvePreviewSystem(const char* path, const VfxColorCurve& curve, VfxSystemDesc& outSystem) {
		if (curve.Empty()) {
			return false;
		}
		const std::string sourcePath = path ? path : "";
		const bool dark = ContainsNoCase(sourcePath, "dark");
		outSystem = {};
		outSystem.name = std::filesystem::path(sourcePath).stem().string();
		if (outSystem.name.empty()) {
			outSystem.name = "ImportedColorCurve";
		}
		outSystem.duration = 0.82f;

		VfxEmitterDesc ribbon = {};
		ribbon.name = "ColorCurveRibbonPreview";
		ribbon.shape = VfxParticleShape::Ribbon;
		ribbon.facingMode = VfxFacingMode::WorldPlane;
		ribbon.material.blendMode = VfxBlendMode::Additive;
		ribbon.material.texturePath = "Res/Effects/slash/texture/T_slash_Ribbon.PNG";
		ribbon.material.emissive = dark ? 3.6f : 4.2f;
		ribbon.material.bloomScale = 1.3f;
		ribbon.material.softness = 0.58f;
		ribbon.material.depthFade = 0.0012f;
		ribbon.burstCount = 3;
		ribbon.lifetimeMin = 0.26f;
		ribbon.lifetimeMax = 0.48f;
		ribbon.velocityMin = 0.10f;
		ribbon.velocityMax = 0.34f;
		ribbon.velocityConeDeg = 12.0f;
		ribbon.drag = 0.22f;
		ribbon.startSize = 0.34f;
		ribbon.endSize = 0.02f;
		ribbon.aspectRatio = 4.2f;
		ribbon.ribbonSegments = 18;
		ribbon.ribbonLength = 2.2f;
		ribbon.ribbonTaper = 0.68f;
		ribbon.localOffset = { 0.0f, 0.52f, 0.24f };
		ribbon.localJitter = { 0.08f, 0.03f, 0.05f };
		ribbon.colorOverLife = curve;
		ribbon.sizeOverLife = MakeSizeCurve(0.88f, 1.0f, 0.02f);
		outSystem.emitters.push_back(ribbon);

		VfxEmitterDesc sparks = {};
		sparks.name = "ColorCurveHotSparks";
		sparks.shape = VfxParticleShape::Spark;
		sparks.facingMode = VfxFacingMode::CameraBillboard;
		sparks.material.blendMode = VfxBlendMode::Additive;
		sparks.material.texturePath = "Res/Effects/slash/texture/T_Spark_M.PNG";
		sparks.material.emissive = dark ? 2.8f : 3.4f;
		sparks.material.bloomScale = 1.1f;
		sparks.material.softness = 0.54f;
		sparks.burstCount = 42;
		sparks.lifetimeMin = 0.08f;
		sparks.lifetimeMax = 0.34f;
		sparks.velocityMin = 1.3f;
		sparks.velocityMax = 6.0f;
		sparks.velocityConeDeg = 48.0f;
		sparks.gravity = -0.4f;
		sparks.drag = 4.2f;
		sparks.startSize = 0.035f;
		sparks.endSize = 0.0f;
		sparks.aspectRatio = 3.2f;
		sparks.localOffset = { -0.06f, 0.34f, 0.34f };
		sparks.localJitter = { 0.34f, 0.12f, 0.22f };
		sparks.colorOverLife = curve;
		sparks.sizeOverLife = MakeSizeCurve(0.04f, 0.014f, 0.0f);
		outSystem.emitters.push_back(sparks);
		return true;
	}

	bool TryLoadSlashSupportColorCurve(const std::filesystem::path& slashRoot, const std::string& sourcePath, ImportedNiagaraElement element, VfxColorCurve& outCurve) {
		outCurve = {};
		std::filesystem::path curvePath;
		if (element == ImportedNiagaraElement::Dark) {
			curvePath = slashRoot / "niagara" / "colorcurve" / "CC_DarkSlash.T3D";
		}
		else if (ContainsNoCase(sourcePath, "laser") || ContainsNoCase(sourcePath, "twocolor")) {
			curvePath = slashRoot / "niagara" / "colorcurve" / "CC_Laser_2.T3D";
		}
		if (curvePath.empty() || !std::filesystem::exists(curvePath)) {
			return false;
		}
		std::string curveText;
		if (!ReadTextFileWithBom(curvePath.string().c_str(), curveText)) {
			return false;
		}
		return ParseUnrealLinearColorCurve(curveText, outCurve);
	}

	VfxEmitterDesc MakeImportedRibbonEmitter(const ImportedNiagaraPalette& palette, ImportedNiagaraKind kind) {
		VfxEmitterDesc emitter = {};
		emitter.name = kind == ImportedNiagaraKind::Sword ? "WeaponCoreRibbon" : "SlashCoreRibbon";
		emitter.shape = VfxParticleShape::Ribbon;
		emitter.facingMode = VfxFacingMode::WorldPlane;
		emitter.material.blendMode = VfxBlendMode::Additive;
		emitter.material.texturePath = palette.ribbonTexture;
		emitter.material.emissive = palette.emissive;
		emitter.material.bloomScale = palette.bloom;
		emitter.material.softness = 0.62f;
		emitter.material.depthFade = 0.0012f;
		emitter.burstCount = kind == ImportedNiagaraKind::Aura ? 1 : 2;
		emitter.lifetimeMin = kind == ImportedNiagaraKind::Aura ? 0.55f : 0.14f;
		emitter.lifetimeMax = kind == ImportedNiagaraKind::Aura ? 0.95f : 0.25f;
		emitter.velocityMin = 0.05f;
		emitter.velocityMax = kind == ImportedNiagaraKind::Aura ? 0.16f : 0.36f;
		emitter.velocityConeDeg = kind == ImportedNiagaraKind::Aura ? 80.0f : 10.0f;
		emitter.drag = 0.20f;
		emitter.startSize = kind == ImportedNiagaraKind::Aura ? 0.18f : 0.30f;
		emitter.endSize = 0.02f;
		emitter.aspectRatio = kind == ImportedNiagaraKind::Sword ? 4.20f : 3.15f;
		emitter.ribbonSegments = kind == ImportedNiagaraKind::Aura ? 22 : 14;
		emitter.ribbonLength = kind == ImportedNiagaraKind::Sword ? 1.35f : 1.90f;
		emitter.ribbonTaper = 0.72f;
		emitter.ribbonArc = kind == ImportedNiagaraKind::Aura ? 0.34f : 0.18f;
		emitter.ribbonNoise = kind == ImportedNiagaraKind::Aura ? 0.16f : 0.08f;
		emitter.ribbonUvScale = kind == ImportedNiagaraKind::Aura ? 1.75f : 1.15f;
		emitter.localOffset = kind == ImportedNiagaraKind::Aura ? XMFLOAT3{ 0.0f, 0.58f, 0.0f } : XMFLOAT3{ 0.0f, 0.46f, 0.20f };
		emitter.localJitter = kind == ImportedNiagaraKind::Aura ? XMFLOAT3{ 0.12f, 0.08f, 0.12f } : XMFLOAT3{ 0.06f, 0.025f, 0.045f };
		emitter.colorOverLife = MakeColorCurve(palette.hot, palette.mid, palette.tail);
		emitter.sizeOverLife = MakeSizeCurve(kind == ImportedNiagaraKind::Aura ? 0.42f : 0.76f, 1.0f, 0.02f);
		return emitter;
	}

	VfxEmitterDesc MakeImportedRibbonHighlightEmitter(const ImportedNiagaraPalette& palette, ImportedNiagaraKind kind) {
		VfxEmitterDesc emitter = MakeImportedRibbonEmitter(palette, kind);
		emitter.name = kind == ImportedNiagaraKind::Sword ? "WeaponHotEdgeRibbon" : "SlashHotEdgeRibbon";
		emitter.material.texturePath = "Res/Effects/slash/texture/T_slash_Ribbon_01.PNG";
		emitter.material.emissive = (std::max)(palette.emissive * 1.55f, 4.2f);
		emitter.material.bloomScale = (std::max)(palette.bloom * 1.35f, 1.45f);
		emitter.material.softness = 0.38f;
		emitter.material.depthFade = 0.0008f;
		emitter.burstCount = kind == ImportedNiagaraKind::Sword ? 2 : 3;
		emitter.lifetimeMin = kind == ImportedNiagaraKind::Aura ? 0.38f : 0.10f;
		emitter.lifetimeMax = kind == ImportedNiagaraKind::Aura ? 0.68f : 0.19f;
		emitter.startSize *= 0.38f;
		emitter.endSize = 0.0f;
		emitter.aspectRatio *= 1.16f;
		emitter.ribbonSegments = (std::max)(emitter.ribbonSegments, kind == ImportedNiagaraKind::Sword ? 22 : 24);
		emitter.ribbonLength *= kind == ImportedNiagaraKind::Sword ? 1.06f : 1.10f;
		emitter.ribbonTaper = (std::max)(emitter.ribbonTaper, 0.86f);
		emitter.ribbonArc *= 0.55f;
		emitter.ribbonNoise *= 0.22f;
		emitter.ribbonUvScale *= 1.35f;
		emitter.localJitter = { emitter.localJitter.x * 0.35f, emitter.localJitter.y * 0.25f, emitter.localJitter.z * 0.35f };
		const XMFLOAT4 hot = { (std::min)(palette.hot.x * 1.25f, 1.0f), (std::min)(palette.hot.y * 1.25f, 1.0f), (std::min)(palette.hot.z * 1.25f, 1.0f), 1.0f };
		const XMFLOAT4 mid = { (std::min)(palette.mid.x * 1.15f, 1.0f), (std::min)(palette.mid.y * 1.15f, 1.0f), (std::min)(palette.mid.z * 1.15f, 1.0f), 0.58f };
		const XMFLOAT4 tail = { palette.tail.x, palette.tail.y, palette.tail.z, 0.0f };
		emitter.colorOverLife = MakeColorCurve(hot, mid, tail);
		emitter.sizeOverLife = MakeSizeCurve(0.32f, 0.62f, 0.0f);
		return emitter;
	}

	VfxEmitterDesc MakeImportedAuraWaveEmitter(const ImportedNiagaraPalette& palette) {
		VfxEmitterDesc emitter = {};
		emitter.name = "AuraMeshProxy";
		emitter.shape = VfxParticleShape::MeshProxy;
		emitter.facingMode = VfxFacingMode::WorldPlane;
		emitter.material.blendMode = VfxBlendMode::Additive;
		emitter.material.texturePath = palette.spriteTexture;
		emitter.material.emissive = palette.emissive * 0.42f;
		emitter.material.bloomScale = palette.bloom * 0.45f;
		emitter.material.softness = 1.65f;
		emitter.material.depthFade = 0.0025f;
		emitter.burstCount = 3;
		emitter.lifetimeMin = 0.55f;
		emitter.lifetimeMax = 1.20f;
		emitter.velocityMin = 0.02f;
		emitter.velocityMax = 0.18f;
		emitter.velocityConeDeg = 92.0f;
		emitter.drag = 0.10f;
		emitter.startSize = 0.72f;
		emitter.endSize = 1.75f;
		emitter.aspectRatio = 1.18f;
		emitter.localOffset = { 0.0f, 0.18f, 0.0f };
		emitter.localJitter = { 0.18f, 0.06f, 0.18f };
		const XMFLOAT4 auraHot = { palette.hot.x * 0.32f, palette.hot.y * 0.32f, palette.hot.z * 0.32f, 0.26f };
		const XMFLOAT4 auraMid = { palette.mid.x * 0.22f, palette.mid.y * 0.22f, palette.mid.z * 0.22f, 0.16f };
		const XMFLOAT4 auraTail = { palette.tail.x, palette.tail.y, palette.tail.z, 0.0f };
		emitter.colorOverLife = MakeColorCurve(auraHot, auraMid, auraTail);
		emitter.sizeOverLife = MakeSizeCurve(0.46f, 1.0f, 1.72f);
		return emitter;
	}

	VfxEmitterDesc MakeImportedSpriteEmitter(const ImportedNiagaraPalette& palette, ImportedNiagaraKind kind, ImportedNiagaraElement element) {
		VfxEmitterDesc emitter = {};
		emitter.name = kind == ImportedNiagaraKind::Sword ? "WeaponElementFlipbook" : "ElementBurst";
		emitter.shape = VfxParticleShape::TextureAtlas;
		emitter.facingMode = VfxFacingMode::CameraBillboard;
		emitter.material.blendMode = VfxBlendMode::Additive;
		emitter.material.texturePath = palette.spriteTexture;
		emitter.material.atlasColumns = palette.atlasColumns;
		emitter.material.atlasRows = palette.atlasRows;
		emitter.material.emissive = palette.emissive * 0.80f;
		emitter.material.bloomScale = palette.bloom;
		emitter.material.softness = 0.78f;
		emitter.material.depthFade = 0.0020f;
		emitter.atlasFrameCount = palette.atlasFrames;
		emitter.flipbookFps = palette.atlasFrames > 1 ? 28.0f : 0.0f;
		emitter.flipbookRandomStart = palette.atlasFrames > 1;
		const bool fastFlipbook = element == ImportedNiagaraElement::Electric || element == ImportedNiagaraElement::Fire;
		emitter.burstCount = kind == ImportedNiagaraKind::Aura ? 6 : (fastFlipbook ? 10 : 18);
		emitter.spawnRate = kind == ImportedNiagaraKind::Aura ? 4.0f : 0.0f;
		emitter.lifetimeMin = kind == ImportedNiagaraKind::Aura ? 0.42f : 0.16f;
		emitter.lifetimeMax = kind == ImportedNiagaraKind::Aura ? 0.95f : (fastFlipbook ? 0.20f : 0.42f);
		emitter.velocityMin = kind == ImportedNiagaraKind::Sword ? 0.18f : 0.28f;
		emitter.velocityMax = kind == ImportedNiagaraKind::Aura ? 0.72f : (fastFlipbook ? 3.10f : 1.65f);
		emitter.velocityConeDeg = kind == ImportedNiagaraKind::Aura ? 92.0f : 64.0f;
		emitter.gravity = palette.gravity * 0.25f;
		emitter.drag = fastFlipbook ? 6.10f : 2.20f;
		emitter.startSize = kind == ImportedNiagaraKind::Aura ? 0.12f : (fastFlipbook ? 0.046f : 0.15f);
		emitter.endSize = 0.02f;
		emitter.aspectRatio = fastFlipbook ? 4.20f : (kind == ImportedNiagaraKind::Sword ? 1.25f : 1.55f);
		emitter.localOffset = kind == ImportedNiagaraKind::Aura ? XMFLOAT3{ 0.0f, 0.42f, 0.0f } : XMFLOAT3{ 0.0f, 0.36f, 0.25f };
		emitter.localJitter = kind == ImportedNiagaraKind::Aura ? XMFLOAT3{ 0.38f, 0.16f, 0.38f } : XMFLOAT3{ 0.42f, 0.12f, 0.18f };
		emitter.colorOverLife = MakeColorCurve(palette.hot, palette.mid, palette.tail);
		emitter.sizeOverLife = fastFlipbook ? MakeSizeCurve(0.042f, 0.105f, 0.0f) : MakeSizeCurve(0.18f, 0.34f, 0.02f);
		return emitter;
	}

	VfxEmitterDesc MakeImportedSparkEmitter(const ImportedNiagaraPalette& palette, ImportedNiagaraKind kind) {
		VfxEmitterDesc emitter = {};
		emitter.name = kind == ImportedNiagaraKind::Aura ? "OrbitingMotes" : "ImpactSparks";
		emitter.shape = VfxParticleShape::Spark;
		emitter.facingMode = VfxFacingMode::CameraBillboard;
		emitter.material.blendMode = VfxBlendMode::Additive;
		emitter.material.texturePath = palette.sparkTexture;
		emitter.material.emissive = palette.emissive * (kind == ImportedNiagaraKind::Aura ? 1.35f : 2.45f);
		emitter.material.bloomScale = palette.bloom * (kind == ImportedNiagaraKind::Aura ? 1.05f : 1.65f);
		emitter.material.softness = kind == ImportedNiagaraKind::Aura ? 0.42f : 0.20f;
		emitter.burstCount = kind == ImportedNiagaraKind::Aura ? 24 : 38;
		emitter.lifetimeMin = kind == ImportedNiagaraKind::Aura ? 0.20f : 0.040f;
		emitter.lifetimeMax = kind == ImportedNiagaraKind::Aura ? 0.52f : 0.145f;
		emitter.velocityMin = kind == ImportedNiagaraKind::Aura ? 0.55f : 3.20f;
		emitter.velocityMax = kind == ImportedNiagaraKind::Aura ? 3.20f : 10.80f;
		emitter.velocityConeDeg = kind == ImportedNiagaraKind::Aura ? 76.0f : 42.0f;
		emitter.gravity = palette.gravity;
		emitter.drag = kind == ImportedNiagaraKind::Aura ? 4.8f : 8.80f;
		emitter.startSize = kind == ImportedNiagaraKind::Aura ? 0.032f : 0.018f;
		emitter.endSize = 0.0f;
		emitter.aspectRatio = kind == ImportedNiagaraKind::Aura ? 1.65f : 10.80f;
		emitter.localOffset = kind == ImportedNiagaraKind::Aura ? XMFLOAT3{ 0.0f, 0.45f, 0.0f } : XMFLOAT3{ -0.10f, 0.30f, 0.38f };
		emitter.localJitter = kind == ImportedNiagaraKind::Aura ? XMFLOAT3{ 0.46f, 0.26f, 0.46f } : XMFLOAT3{ 0.36f, 0.13f, 0.22f };
		emitter.colorOverLife = MakeColorCurve(palette.hot, palette.mid, palette.tail);
		emitter.sizeOverLife = kind == ImportedNiagaraKind::Aura
			? MakeSizeCurve(0.030f, 0.020f, 0.0f)
			: MakeSizeCurve(0.020f, 0.010f, 0.0f);
		return emitter;
	}

	VfxEmitterDesc MakeImportedSmokeEmitter(const ImportedNiagaraPalette& palette, ImportedNiagaraKind kind) {
		VfxEmitterDesc emitter = {};
		emitter.name = kind == ImportedNiagaraKind::Aura ? "SoftAuraFog" : "ResidualSmoke";
		emitter.shape = VfxParticleShape::Smoke;
		emitter.facingMode = VfxFacingMode::CameraBillboard;
		emitter.material.blendMode = VfxBlendMode::Alpha;
		emitter.material.texturePath = palette.smokeTexture;
		emitter.material.emissive = 0.16f;
		emitter.material.bloomScale = 0.0f;
		emitter.material.softness = 2.25f;
		emitter.material.depthFade = 0.0040f;
		emitter.burstCount = kind == ImportedNiagaraKind::Aura ? 12 : 8;
		emitter.spawnRate = kind == ImportedNiagaraKind::Aura ? 8.0f : 0.0f;
		emitter.lifetimeMin = kind == ImportedNiagaraKind::Aura ? 0.72f : 0.36f;
		emitter.lifetimeMax = kind == ImportedNiagaraKind::Aura ? 1.40f : 0.78f;
		emitter.velocityMin = 0.08f;
		emitter.velocityMax = kind == ImportedNiagaraKind::Aura ? 0.66f : 0.90f;
		emitter.velocityConeDeg = 88.0f;
		emitter.gravity = 0.14f;
		emitter.drag = 1.25f;
		emitter.startSize = kind == ImportedNiagaraKind::Aura ? 0.32f : 0.20f;
		emitter.endSize = kind == ImportedNiagaraKind::Aura ? 0.95f : 0.72f;
		emitter.aspectRatio = 1.20f;
		emitter.localOffset = kind == ImportedNiagaraKind::Aura ? XMFLOAT3{ 0.0f, 0.35f, 0.0f } : XMFLOAT3{ 0.0f, 0.13f, 0.08f };
		emitter.localJitter = kind == ImportedNiagaraKind::Aura ? XMFLOAT3{ 0.62f, 0.20f, 0.62f } : XMFLOAT3{ 0.42f, 0.10f, 0.30f };
		const XMFLOAT4 smokeMid = { palette.smoke.x * 0.75f, palette.smoke.y * 0.75f, palette.smoke.z * 0.75f, palette.smoke.w * 0.72f };
		const XMFLOAT4 smokeTail = { palette.smoke.x * 0.25f, palette.smoke.y * 0.25f, palette.smoke.z * 0.25f, 0.0f };
		emitter.colorOverLife = MakeColorCurve(palette.smoke, smokeMid, smokeTail);
		emitter.sizeOverLife = MakeSizeCurve(0.16f, 0.48f, 0.82f);
		return emitter;
	}

	VfxEmitterDesc MakeImportedMeshParticleEmitter(const ImportedNiagaraPalette& palette, ImportedNiagaraKind kind, ImportedNiagaraElement element) {
		VfxEmitterDesc emitter = {};
		emitter.name = kind == ImportedNiagaraKind::Aura ? "AuraMeshParticles" : "MeshParticleShards";
		emitter.shape = VfxParticleShape::MeshProxy;
		emitter.facingMode = VfxFacingMode::WorldPlane;
		emitter.material.blendMode = VfxBlendMode::Additive;
		emitter.material.texturePath = (palette.spriteTexture && palette.spriteTexture[0] != '\0') ? palette.spriteTexture : palette.ribbonTexture;
		emitter.material.emissive = palette.emissive * 1.15f;
		emitter.material.bloomScale = palette.bloom * 0.90f;
		emitter.material.softness = 0.42f;
		emitter.material.depthFade = 0.0020f;
		emitter.burstCount = kind == ImportedNiagaraKind::Aura ? 5 : 7;
		emitter.spawnRate = kind == ImportedNiagaraKind::Aura ? 2.0f : 0.0f;
		emitter.lifetimeMin = kind == ImportedNiagaraKind::Aura ? 0.45f : 0.20f;
		emitter.lifetimeMax = kind == ImportedNiagaraKind::Aura ? 0.95f : 0.48f;
		emitter.velocityMin = kind == ImportedNiagaraKind::Aura ? 0.28f : 1.15f;
		emitter.velocityMax = kind == ImportedNiagaraKind::Aura ? 1.20f : 3.80f;
		emitter.velocityConeDeg = kind == ImportedNiagaraKind::Aura ? 86.0f : 48.0f;
		emitter.gravity = element == ImportedNiagaraElement::Rock ? -1.2f : palette.gravity * 0.45f;
		emitter.drag = kind == ImportedNiagaraKind::Aura ? 2.1f : 4.0f;
		emitter.startSize = kind == ImportedNiagaraKind::Aura ? 0.16f : 0.11f;
		emitter.endSize = kind == ImportedNiagaraKind::Aura ? 0.04f : 0.0f;
		emitter.aspectRatio = 1.0f;
		emitter.localOffset = kind == ImportedNiagaraKind::Aura ? XMFLOAT3{ 0.0f, 0.42f, 0.0f } : XMFLOAT3{ 0.0f, 0.32f, 0.28f };
		emitter.localJitter = kind == ImportedNiagaraKind::Aura ? XMFLOAT3{ 0.46f, 0.18f, 0.46f } : XMFLOAT3{ 0.22f, 0.10f, 0.18f };
		emitter.meshScale = element == ImportedNiagaraElement::Rock ? 1.25f : 0.86f;
		emitter.meshSpin = kind == ImportedNiagaraKind::Aura ? 1.8f : 7.5f;
		emitter.meshRandomYaw = true;
		emitter.colorOverLife = MakeColorCurve(palette.hot, palette.mid, palette.tail);
		emitter.sizeOverLife = MakeSizeCurve(0.85f, 1.0f, 0.02f);
		if (element == ImportedNiagaraElement::Wind || element == ImportedNiagaraElement::Mystic) {
			emitter.moduleFlags |= VfxEmitterModule_Orbit;
			emitter.orbitStrength = 1.3f;
		}
		return emitter;
	}

	bool HasDynamicParamHint(const ImportedNiagaraJsonHints& hints, std::initializer_list<const char*> tokens) {
		for (const std::string& name : hints.dynamicParameterNames) {
			for (const char* token : tokens) {
				if (ContainsNoCase(name, token)) {
					return true;
				}
			}
		}
		return false;
	}

	void ApplyImportedJsonHints(VfxSystemDesc& system, const ImportedNiagaraJsonHints& hints) {
		if (!hints.found) {
			return;
		}
		const bool wantsBeam =
			hints.hasBeamModule ||
			ContainsNoCase(hints.signal, "Laser") ||
			ContainsNoCase(hints.signal, "Lightning") ||
			ContainsNoCase(hints.signal, "Electric");
		for (VfxEmitterDesc& emitter : system.emitters) {
			if (hints.hasSortingHint) {
				emitter.sortMode = hints.sortMode;
			}
			if (wantsBeam && emitter.shape == VfxParticleShape::Ribbon) {
				emitter.beamMode = true;
				emitter.beamLength = (std::max)(emitter.beamLength, emitter.ribbonLength > 0.0f ? emitter.ribbonLength : 1.65f);
				emitter.beamTangentStrength = (std::max)(emitter.beamTangentStrength, ContainsNoCase(hints.signal, "Laser") ? 0.06f : 0.22f);
				emitter.beamEndpointJitter = (std::max)(emitter.beamEndpointJitter, ContainsNoCase(hints.signal, "Laser") ? 0.025f : 0.14f);
				emitter.ribbonNoise = (std::max)(emitter.ribbonNoise, ContainsNoCase(hints.signal, "Laser") ? 0.025f : 0.12f);
				emitter.ribbonUvScale = (std::max)(emitter.ribbonUvScale, 1.35f);
			}
			if (hints.hasDynamicMaterialParameters) {
				emitter.moduleFlags |= VfxEmitterModule_DynamicMaterial;
				emitter.dynamicMaterialScale = (std::max)(emitter.dynamicMaterialScale, 1.0f);
				emitter.material.materialFlags |= 1u;
				const bool wantsDissolve = HasDynamicParamHint(hints, { "Dissolve", "Erosion", "Mask", "Alpha", "Opacity" });
				const bool wantsDistortion = HasDynamicParamHint(hints, { "Distort", "Refraction", "Flow", "UV", "Pan", "Noise" });
				const bool wantsEmissive = HasDynamicParamHint(hints, { "Emissive", "Glow", "Bloom", "Power", "Intensity", "Color", "Tint" });
				if (wantsEmissive) {
					emitter.material.emissive = (std::max)(emitter.material.emissive, emitter.shape == VfxParticleShape::Spark ? 4.0f : 2.6f);
					emitter.material.bloomScale = (std::max)(emitter.material.bloomScale, emitter.shape == VfxParticleShape::Spark ? 1.8f : 1.25f);
				}
				if (emitter.shape == VfxParticleShape::Spark) {
					emitter.material.dissolveStrength = (std::min)((std::max)(emitter.material.dissolveStrength, 0.06f), 0.16f);
					emitter.material.distortionStrength = (std::min)((std::max)(emitter.material.distortionStrength, 0.04f), 0.08f);
				}
				else {
					emitter.material.dissolveStrength = (std::max)(emitter.material.dissolveStrength, 0.18f);
					emitter.material.distortionStrength = (std::max)(emitter.material.distortionStrength, 0.18f);
				}
				if (wantsDissolve && emitter.shape != VfxParticleShape::Spark) {
					emitter.material.dissolveStrength = (std::max)(emitter.material.dissolveStrength, 0.34f);
				}
				if (wantsDistortion && emitter.shape != VfxParticleShape::Spark) {
					emitter.material.distortionStrength = (std::max)(emitter.material.distortionStrength, 0.36f);
				}
			}
			if (!hints.hasSubUVAnimation && emitter.shape == VfxParticleShape::TextureAtlas) {
				emitter.atlasFrameCount = 1;
				emitter.flipbookFps = 0.0f;
				emitter.flipbookRandomStart = false;
			}
			if (hints.hasCurlNoise) {
				emitter.moduleFlags |= VfxEmitterModule_CurlNoise;
				emitter.curlNoiseStrength = (std::max)(emitter.curlNoiseStrength,
					emitter.shape == VfxParticleShape::Smoke ? 1.35f : 0.85f);
				emitter.curlNoiseFrequency = (std::max)(emitter.curlNoiseFrequency,
					emitter.shape == VfxParticleShape::Spark ? 4.2f : 2.35f);
				emitter.localJitter.x *= 1.18f;
				emitter.localJitter.z *= 1.18f;
				emitter.drag *= 0.92f;
			}
			if (hints.hasVortexForce && (emitter.shape == VfxParticleShape::Ring || emitter.shape == VfxParticleShape::MeshProxy)) {
				emitter.moduleFlags |= VfxEmitterModule_Vortex;
				emitter.vortexStrength = emitter.vortexStrength == 0.0f ? 2.4f : emitter.vortexStrength;
				emitter.vortexRadius = (std::max)(emitter.vortexRadius, emitter.endSize * 1.6f);
				emitter.angularVelocity = emitter.angularVelocity == 0.0f ? 1.6f : emitter.angularVelocity;
				emitter.material.distortionStrength = (std::max)(emitter.material.distortionStrength, 0.42f);
			}
			if (hints.kind == ImportedNiagaraKind::Aura &&
				(emitter.shape == VfxParticleShape::Ring || emitter.shape == VfxParticleShape::MeshProxy || emitter.shape == VfxParticleShape::Smoke)) {
				emitter.moduleFlags |= VfxEmitterModule_Orbit;
				emitter.orbitStrength = emitter.orbitStrength == 0.0f ? 1.8f : emitter.orbitStrength;
			}
			if (hints.hasSpawnRate && emitter.spawnRate <= 0.0f && emitter.shape == VfxParticleShape::Smoke) {
				emitter.spawnRate = 5.0f;
			}
		}
	}

	VfxSortMode DetectImportedSortMode(const VfxImportReport& report, const ImportedNiagaraJsonHints& hints) {
		if (hints.hasSortingHint) {
			return hints.sortMode;
		}
		for (const std::string& hint : report.rendererHints) {
			const VfxSortMode mode = ParseSortMode(hint, VfxSortMode::DepthBackToFront);
			if (mode != VfxSortMode::DepthBackToFront || ContainsNoCase(hint, "Sort")) {
				return mode;
			}
		}
		return VfxSortMode::DepthBackToFront;
	}

	void ApplyImportedJsonMaterialTextures(VfxSystemDesc& system,
		const ImportedNiagaraJsonHints& hints,
		const std::filesystem::path& slashRoot,
		ImportedNiagaraElement element,
		ImportedNiagaraKind kind,
		VfxImportReport* report) {
		if (!hints.found) {
			return;
		}
		const ImportedMaterialSemantics semantic = BuildImportedMaterialSemantics(slashRoot, hints, element, kind);
		if (report) {
			if (!semantic.elementTexture.empty()) {
				AddUnique(report->textureRefs, semantic.elementTexture);
			}
			if (!semantic.ribbonTexture.empty()) {
				AddUnique(report->textureRefs, semantic.ribbonTexture);
			}
			if (!semantic.distortionTexture.empty()) {
				AddUnique(report->textureRefs, semantic.distortionTexture);
			}
			if (!semantic.noiseTexture.empty()) {
				AddUnique(report->textureRefs, semantic.noiseTexture);
			}
			if (!semantic.normalTexture.empty()) {
				AddUnique(report->textureRefs, semantic.normalTexture);
			}
			if (!semantic.sparkTexture.empty()) {
				AddUnique(report->textureRefs, semantic.sparkTexture);
			}
			if (!semantic.smokeTexture.empty()) {
				AddUnique(report->textureRefs, semantic.smokeTexture);
			}
			if (!semantic.auraTexture.empty()) {
				AddUnique(report->textureRefs, semantic.auraTexture);
			}
			report->textureRefCount = report->textureRefs.size();
		}

		for (VfxEmitterDesc& emitter : system.emitters) {
			if (!semantic.noiseTexture.empty()) {
				emitter.material.noiseTexturePath = semantic.noiseTexture;
			}
			if (!semantic.normalTexture.empty() &&
				emitter.shape != VfxParticleShape::Smoke &&
				emitter.shape != VfxParticleShape::Spark) {
				emitter.material.normalTexturePath = semantic.normalTexture;
			}
			if (!semantic.distortionTexture.empty() &&
				emitter.shape != VfxParticleShape::Smoke &&
				emitter.shape != VfxParticleShape::Spark) {
				emitter.material.flowTexturePath = semantic.distortionTexture;
				emitter.material.distortionStrength = (std::max)(emitter.material.distortionStrength, semantic.hasDistortionMaterial ? 0.68f : 0.42f);
			}
			if (semantic.hasDynamicMaterial) {
				emitter.moduleFlags |= VfxEmitterModule_DynamicMaterial;
				emitter.dynamicMaterialScale = (std::max)(emitter.dynamicMaterialScale, semantic.hasDistortionMaterial ? 1.45f : 1.05f);
			}

			if (emitter.shape == VfxParticleShape::Ribbon && !semantic.ribbonTexture.empty() &&
				!ContainsNoCase(emitter.name, "HotEdge")) {
				emitter.material.texturePath = semantic.ribbonTexture;
				emitter.material.materialFlags |= 1u;
			}
			else if ((emitter.shape == VfxParticleShape::Ring || emitter.shape == VfxParticleShape::MeshProxy) && !semantic.auraTexture.empty()) {
				emitter.material.texturePath = semantic.auraTexture;
				emitter.material.materialFlags |= 1u;
			}
			else if (emitter.shape == VfxParticleShape::Spark && !semantic.sparkTexture.empty()) {
				emitter.material.texturePath = semantic.sparkTexture;
				emitter.material.flowTexturePath.clear();
				emitter.material.normalTexturePath.clear();
				emitter.material.dissolveStrength = (std::min)(emitter.material.dissolveStrength, 0.12f);
				emitter.material.distortionStrength = (std::min)(emitter.material.distortionStrength, 0.06f);
			}
			else if (emitter.shape == VfxParticleShape::Smoke && !semantic.smokeTexture.empty()) {
				emitter.material.texturePath = semantic.smokeTexture;
				emitter.material.flowTexturePath.clear();
				emitter.material.normalTexturePath.clear();
			}
			else if (emitter.shape == VfxParticleShape::TextureAtlas && !semantic.elementTexture.empty()) {
				const bool preserveSubUvAtlas =
					ClassifySlashTexturePath(emitter.material.texturePath).flipbook ||
					(hints.hasSubUVAnimation &&
						(element == ImportedNiagaraElement::Electric || element == ImportedNiagaraElement::Fire));
				if (!preserveSubUvAtlas) {
					emitter.material.texturePath = semantic.elementTexture;
				}
				if (semantic.elementIsFlipbook) {
					emitter.material.atlasColumns = semantic.elementAtlasColumns;
					emitter.material.atlasRows = semantic.elementAtlasRows;
					emitter.atlasFrameCount = semantic.elementAtlasFrames;
					emitter.flipbookFps = emitter.flipbookFps > 0.0f ? emitter.flipbookFps : 30.0f;
					emitter.flipbookRandomStart = true;
				}
				emitter.material.materialFlags |= 1u;
			}
		}

		if (kind == ImportedNiagaraKind::Sword && !semantic.elementTexture.empty()) {
			for (VfxEmitterDesc& emitter : system.emitters) {
				if (emitter.shape == VfxParticleShape::Ribbon && semantic.ribbonTexture.empty()) {
					emitter.material.texturePath = semantic.elementTexture;
					emitter.material.materialFlags |= 1u;
				}
			}
		}
	}

	std::map<std::string, std::string> ReadMaterialPreviews(VfxImportReport& report) {
		std::map<std::string, std::string> bindings;
		std::ifstream file("Res/Effects/niagara_material_previews.tsv");
		std::string line;
		while (std::getline(file, line)) {
			line = Trim(line);
			if (line.empty() || line.front() == '#') continue;
			const auto tab = line.find('\t');
			if (tab == std::string::npos) { AddImportWarning(&report,"Invalid material preview entry (expected TAB)."); continue; }
			const auto source = Trim(line.substr(0, tab)), path = Trim(line.substr(tab+1));
			const auto normalized = std::filesystem::path(path).lexically_normal().generic_string();
			TextureDimensionInfo png;
			if (source.empty() || source.front() != '/' || normalized.rfind("Res/Effects/", 0) != 0 ||
				normalized != path || !TryReadPngDimensions(path, png)) {
				AddImportWarning(&report, "Invalid or unavailable material preview: " + source + " -> " + path);
				continue;
			}
			if (!bindings.emplace(source, path).second) {
				bindings[source].clear();
				AddImportWarning(&report, "Ambiguous material preview: " + source);
			}
		}
		return bindings;
	}

	void ApplyCompiledParticleDynamics(const NiagaraDynamics::Result& d, bool mesh, bool standardSizeBinding,
		VfxEmitterDesc& e, VfxImportReport& report) {
		auto& p=e.sourceParticle;
		auto& row=report.rendererHints.back();
		if(d.dimensionsKnown && standardSizeBinding) {
			p.uniformRandom=d.uniformRandom;
			if(mesh) {
				// Epic GLTFExporter ConvertScale: (X,Z,Y); lengths in the GLB
				// are already metres. A Niagara mesh scale is dimensionless.
				auto toGlb=[](const std::array<float,3>& v)->XMFLOAT3{return {v[0],v[2],v[1]};};
				p.meshScale=true; p.meshA=toGlb(d.sizeA); p.meshB=toGlb(d.sizeB);
				p.updateRandomA=toGlb(d.updateRandomA); p.updateRandomB=toGlb(d.updateRandomB);
				for(const auto& k:d.scaleKeys) p.meshScaleOverLife.keys.push_back({k[0],{k[1],k[3],k[2],1}});
				row+=" | source mesh: unitless birth XYZ and normalized-age scale in exported axes";
			} else {
				constexpr float cm=IsekaiWorldUnits::WorldUnitsPerMeter*0.01f;
				p.spriteSize=true;
				p.spriteA={d.sizeA[0]*cm,d.sizeA[1]*cm}; p.spriteB={d.sizeB[0]*cm,d.sizeB[1]*cm};
				p.updateRandomA={d.updateRandomA[0],d.updateRandomA[1],1};
				p.updateRandomB={d.updateRandomB[0],d.updateRandomB[1],1};
				for(const auto& k:d.scaleKeys) p.spriteScaleOverLife.keys.push_back({k[0],{k[1],k[2]}});
				row+=" | source sprite: full width/height (cm converted once to m), normalized-age scale";
			}
			// A scalar size curve in this section would contradict the active
			// source channel and be misleading to tools inspecting the graph.
			e.sizeOverLife={}; e.aspectRatio=1;
		} else AddImportWarning(&report,e.name+": source dimensions not proven (or nonstandard renderer binding); size is preview only.");
		if(d.scheduleKnown) {
			p.emission=true; p.infinite=d.infinite;
			e.burstCount=static_cast<int>(d.burst); e.spawnRate=d.rate; e.duration=d.duration;
			row+=" | source emission: burst="+std::to_string(e.burstCount)+", rate="+std::to_string(e.spawnRate)+
				"/s, loopSeconds="+std::to_string(e.duration)+(d.infinite?", owner-bounded loop":", finite");
		} else AddImportWarning(&report,e.name+": source burst/loop schedule not proven; remaining schedule is preview only.");
		if(d.lifetimeKnown) {
			p.lifetime=true;
			e.lifetimeMin=(std::min)(d.lifetimeA,d.lifetimeB); e.lifetimeMax=(std::max)(d.lifetimeA,d.lifetimeB);
			row+=" | source particle lifetime="+std::to_string(e.lifetimeMin)+".."+std::to_string(e.lifetimeMax)+" seconds";
		}
		if(!d.reason.empty()) row+=" | "+d.reason;
	}

	bool ApplySourceRendererLayout(const NiagaraT3d::Source& src, const ImportedNiagaraPalette& palette,
		ImportedNiagaraKind kind, ImportedNiagaraElement element,
		VfxSystemDesc& system, VfxImportReport& report) {
		std::vector<VfxEmitterDesc> layers;
		const auto materials = ReadMaterialPreviews(report);
		NiagaraLocal::Registry resources(report.warnings);
		report.rendererHints.clear();
		report.rendererCount = 0;
		for (const auto& handle : src.handles) {
			if (!handle.enabled) continue;
			const auto owner = src.emitters.find(handle.instance);
			const auto* selected = owner == src.emitters.end() ? nullptr : src.Selected(owner->second, handle);
			if (!selected) {
				AddImportWarning(&report, "Unresolved or ambiguous emitter version: " + handle.name + "; layer omitted.");
				continue;
			}
			// Follow the version's declared ordering, not the order of duplicated object declarations.
			float sourceRate=0.0f;
			const bool hasRate=src.DirectRate(owner->second,handle,*selected,sourceRate);
			std::istringstream refs(selected->rendererList);
			std::string ref;
			while (std::getline(refs, ref, ',')) {
				const auto key = NiagaraT3d::Between(ref, "'", '\'');
				const auto def = owner->second.renderers.find(key);
				if (def == owner->second.renderers.end()) {
					AddImportWarning(&report, handle.name + ": unresolved renderer reference " + ref);
					continue;
				}
				const auto& source = def->second;
				if (!source.enabled) continue;
				++report.rendererCount;
				const std::string id = handle.name + "/" + key;
				const std::string grid = std::to_string(source.columns) + "x" + std::to_string(source.rows);
				std::string sourceMaterial = source.material;
				if (source.overrideMaterials && source.materialOverrides.size() == 1 &&
					source.materialOverrides.begin()->first == "OverrideMaterials(0)") sourceMaterial = source.materialOverrides.begin()->second;
				std::string slots;
				for (const auto& [slot, value] : source.meshes) {
					slots += " | " + slot + "=" + value;
					if (!value.empty()) AddUnique(report.staticMeshRefs,value);
				}
				if (source.overrideMaterials)
					for (const auto& [slot, value] : source.materialOverrides) {
						slots += " | " + slot + "=" + value;
						if (!value.empty()) AddUnique(report.materialRefs,value);
					}
				report.rendererHints.push_back(id + " | " + source.type + " | material=" + sourceMaterial +
					" | SourceSubUV=" + (source.validGrid ? grid : "invalid") + " | facing=" + source.facing +
					" | alignment=" + source.alignment + " | sort=" + source.sort + slots);
				VfxEmitterDesc layer;
				const auto* surface=resources.Get(sourceMaterial,false);
				if (source.type == "NiagaraSpriteRendererProperties") {
					// Simulation is still a preview; choose its envelope from exported
					// surface semantics, not words in the material/emitter name.
					layer = surface && surface->mode=="MASK"
						? MakeImportedSmokeEmitter(palette, kind) : MakeImportedSpriteEmitter(palette, kind, element);
					layer.shape = VfxParticleShape::TextureAtlas;
				} else if (source.type == "NiagaraRibbonRendererProperties") {
					layer = MakeImportedRibbonEmitter(palette, kind);
				} else if (source.type == "NiagaraMeshRendererProperties") {
					layer = MakeImportedMeshParticleEmitter(palette, kind, element);
					layer.shape=VfxParticleShape::SourceMesh;
					layer.meshPath.clear();
					layer.renderEnabled=false;
					// GLB positions are already in metres. Legacy proxy sizes were
					// sprite diameters, not a scale for authored indexed geometry.
					layer.meshScale=layer.startSize=layer.endSize=1;
					layer.sizeOverLife={};
					for (const auto& [slot,value]:source.meshes) layer.sourceMeshSlots.push_back(slot+"="+value);
					if (source.overrideMaterials)
						for (const auto& [slot,value]:source.materialOverrides) layer.sourceMeshMaterialSlots.push_back(slot+"="+value);
					if (source.simpleMeshBinding && source.meshes.size()==1 && source.meshes.begin()->first=="Meshes(0)") {
						if (const auto* binding=resources.Get(source.meshes.begin()->second,true))
							layer.meshPath=NiagaraLocal::Blob(binding->sha,true);
					}
					if(layer.meshPath.empty()) AddImportWarning(&report,id+": source geometry is unavailable or not a single static binding; no proxy submitted.");
				} else {
					AddImportWarning(&report, id + ": unsupported renderer " + source.type + "; omitted.");
					continue;
				}
				layer.name = id;
				layer.sourceRenderer=source.type;
				if (hasRate) {
					layer.spawnRate=sourceRate; // particles / second before EmitterState scalability or culling.
					report.rendererHints.back() += " | base SpawnRate="+std::to_string(sourceRate)+
						"/s (wired EmitterUpdate, matching emitter/system constants)";
				}
				layer.material.name = sourceMaterial;
				if (!sourceMaterial.empty()) AddUnique(report.materialRefs, sourceMaterial);
				if (source.facing == "FaceCamera" || source.facing == "Screen")
					layer.facingMode = VfxFacingMode::CameraBillboard;
				if (source.sort == "None") layer.sortMode = VfxSortMode::None;
				if (source.sort == "ViewDepth") layer.sortMode = VfxSortMode::DepthBackToFront;
				if (source.dynamicMaterial) AddImportWarning(&report, id + ": user-bound material is not resolved.");
				int firstFrame=0, lastFrame=0; float loops=0;
				const bool hasRange=owner->second.versions.size()==1 && source.type=="NiagaraSpriteRendererProperties" &&
					source.validGrid && owner->second.subuv.Range(handle.name,firstFrame,lastFrame,loops) &&
					lastFrame < source.columns*source.rows;
				if (hasRange)
					report.rendererHints.back() += " | SubUV constants: first="+std::to_string(firstFrame)+
						", last="+std::to_string(lastFrame)+", loops="+std::to_string(loops);
				if (source.blendFrames>=0)
					report.rendererHints.back() += source.blendFrames ? " | blendFrames=true" : " | blendFrames=false";
				if (source.blendFrames==0) layer.material.materialFlags |= VfxMaterialDesc::DiscreteSubUV;
				// Keep the source grid even on a withheld layer: a later audited mapping can
				// draw it on re-import. Never draw an unbound texture as proof of the source.
				layer.material.atlasColumns=source.validGrid?source.columns:1;
				layer.material.atlasRows=source.validGrid?source.rows:1;
				layer.material.atlasIndex=hasRange?firstFrame:0;
				layer.atlasFrameCount=hasRange?lastFrame-firstFrame+1:1;
				layer.flipbookFps=0.0f;
				layer.flipbookRandomStart=false;
				const auto binding = materials.find(sourceMaterial);
				TextureDimensionInfo png;
				const bool mesh=layer.shape==VfxParticleShape::SourceMesh;
				const bool geometryReady=!mesh || (!layer.meshPath.empty() && source.overrideMaterials && source.materialOverrides.size()==1 &&
					source.materialOverrides.begin()->first=="OverrideMaterials(0)");
				// A glTF UV0 surface is portable for a sprite or static mesh, not a
				// substitute for a UE shader graph or simulation. No invented tint/noise.
				if(surface && geometryReady && !source.dynamicMaterial && source.validGrid && source.columns==1 && source.rows==1 &&
					(mesh || source.type=="NiagaraSpriteRendererProperties") &&
					TryReadPngDimensions(NiagaraLocal::Blob(surface->sha,false),png)) {
					auto f=surface->factor;
					NiagaraCompiledColor::Result particleColor{};
					const auto gpu=owner->second.scripts.find(selected->gpuScript);
					if (!mesh) report.rendererHints.back()+=" | source GPU script="+selected->gpuScript+
						(gpu==owner->second.scripts.end()?" unavailable":", usage="+gpu->second.usage+
							", versions="+std::to_string(gpu->second.sources.size())+
							", cached shader bytes="+std::to_string(gpu->second.cachedGpuTranslation.size())+
							(gpu->second.malformed?", ambiguous":""));
					if(!mesh && selected->compute && source.standardParticleColor && gpu!=owner->second.scripts.end() &&
						!gpu->second.malformed && gpu->second.usage=="ParticleGPUComputeScript" &&
						gpu->second.sources.size()==1 && gpu->second.sources.count(gpu->second.exposed)==1 &&
						NiagaraCompiledColor::TryRead(gpu->second.cachedGpuTranslation,particleColor)) {
						for(size_t c=0;c<3;++c) f[c]*=particleColor.rgb[c];
						layer.sourceColorCoverage="compiled_particle_update_rgb_x_static_bake";
						report.rendererHints.back()+=" | compiled ParticleUpdate RGB ("+std::to_string(particleColor.rgb[0])+","+
							std::to_string(particleColor.rgb[1])+","+std::to_string(particleColor.rgb[2])+
							"), alpha multiplier "+std::to_string(particleColor.alphaMultiplier)+
							" times dynamic Emitter.AlphaScale (not a constant; using exported surface alpha)";
					}
					const uint32_t discrete=layer.material.materialFlags & VfxMaterialDesc::DiscreteSubUV;
					layer.material={};
					layer.material.name=sourceMaterial;
					layer.material.texturePath=NiagaraLocal::Blob(surface->sha,false);
					layer.material.atlasColumns=layer.material.atlasRows=1;
					layer.material.blendMode=VfxBlendMode::Alpha;
					layer.material.materialFlags=discrete|VfxMaterialDesc::StaticUnlitBaseColor;
					if(surface->mode=="MASK") layer.material.materialFlags|=VfxMaterialDesc::SourceAlphaMask;
					if(surface->mode=="OPAQUE") layer.material.materialFlags|=VfxMaterialDesc::SourceOpaque;
					layer.material.sourceAlphaCutoff=surface->cutoff;
					layer.material.bloomScale=0;
					layer.colorOverLife.keys={{0.0f,{f[0],f[1],f[2],f[3]}},{1.0f,{f[0],f[1],f[2],f[3]}}};
					layer.moduleFlags &= ~VfxEmitterModule_DynamicMaterial;
					layer.emissiveOverLife={}; layer.dissolveOverLife={}; layer.distortionOverLife={}; layer.uvScrollOverLife={};
					layer.sourceMaterialCoverage="exported_static_unlit_uv0";
					layer.renderEnabled=true;
					report.rendererHints.back()+=" | exported static unlit UV0, "+surface->mode+"; UE graph/dynamic inputs unverified";
				} else if (!mesh && binding != materials.end() && !source.dynamicMaterial && source.validGrid &&
					TryReadPngDimensions(binding->second,png) && png.width % source.columns == 0 && png.height % source.rows == 0) {
					layer.material.texturePath = binding->second;
					layer.sourceMaterialCoverage="reviewed_sprite_preview";
					if (layer.atlasFrameCount>1)
						report.rendererHints.back() += " | playback=one normalized-age preview; source frame range applied";
					if (hasRange && loops!=1.0f) AddImportWarning(&report,id+": multi-loop timing is not translated.");
					report.rendererHints.back() += " | authored preview=" + binding->second;
				} else {
					AddImportWarning(&report, id + ": rendering withheld; no verified compatible local image binding. Source parameters retained.");
					layer.material.texturePath.clear();
					layer.sourceMaterialCoverage="unsupported";
					layer.renderEnabled=false;
				}
				if(mesh || source.type=="NiagaraSpriteRendererProperties") {
					const auto dynamics=NiagaraDynamics::Read(src,owner->second,handle,*selected,mesh);
					ApplyCompiledParticleDynamics(dynamics,mesh,source.standardParticleSize,layer,report);
				}
				if(!hasRate && !layer.sourceParticle.emission)
					AddImportWarning(&report,id+": no constant active rate or complete source schedule; emission is preview only.");
				layers.push_back(std::move(layer));
			}
		}
		report.materialRefCount = report.materialRefs.size();
		system.emitters = std::move(layers);
		// A looping Niagara component lives until its owner ends it. A one-shot
		// gallery event without an explicit owner window shows one authored cycle,
		// not the duration of the old generic flame/smoke template. Leave mixed
		// imports enough time for both the native and unresolved preview layers.
		float nativeWindow=0.0f;
		bool allSchedulesKnown=!system.emitters.empty();
		for(const auto& e:system.emitters) {
			allSchedulesKnown &= e.sourceParticle.emission;
			if(e.sourceParticle.emission) nativeWindow=(std::max)(nativeWindow,e.duration);
		}
		if(nativeWindow>0.0f) system.duration=allSchedulesKnown?nativeWindow:(std::max)(system.duration,nativeWindow);
		if (!system.emitters.empty() && std::none_of(system.emitters.begin(),system.emitters.end(),[](const auto& e){return e.renderEnabled;}))
			AddImportWarning(&report,"Source metadata retained, NO renderable layers. This is not a playable effect.");
		AddImportWarning(&report, "Partial source reconstruction: active renderer topology/material references are read from T3D. "
			"Individually evidenced dimensions, age-scale curves, schedules, particle life, base rates and frame ranges are mapped. Full spawn/update stacks, material graph, "
			"dynamic bindings, alignment, GPU simulation and rendered parity are NOT reproduced; remaining timing, motion and color are previews.");
		if (system.emitters.empty()) {
			report.errors.push_back("No supported active source renderer; refusing to invent a replacement system.");
			return false;
		}
		return true;
	}

	bool BuildImportedNiagaraTemplate(const char* path, VfxImportReport& report, VfxSystemDesc& outSystem,
		const NiagaraT3d::Source& src) {
		const std::string sourcePath = path ? path : "";
		if (src.system) {
			const auto e = DetectImportedNiagaraElement(outSystem.name);
			const auto kind = DetectImportedNiagaraKind(outSystem.name);
			report.emitterCount = src.handles.size();
			report.materialRefs.clear();
			report.textureRefs.clear();
			report.textureRefCount = 0;
			if (!ApplySourceRendererLayout(src, MakeImportedNiagaraPalette(e), kind, e, outSystem, report)) return false;
			AppendEmitterMaterialLayerSummaries(outSystem, &report);
			AppendTextureAuditSummaries(outSystem, &report);
			return true;
		}
		std::string signal = sourcePath;
		for (const std::string& material : report.materialRefs) {
			signal += " ";
			signal += material;
		}
		for (const std::string& texture : report.textureRefs) {
			signal += " ";
			signal += texture;
		}
		const std::filesystem::path sourceFile(sourcePath);
		const std::filesystem::path slashRoot = sourceFile.parent_path().parent_path().parent_path();
		const std::filesystem::path jsonSidecar = slashRoot / "NiagaraExport" / (sourceFile.stem().string() + ".niagara.json");
		ImportedNiagaraJsonHints jsonHints = {};
		if (std::filesystem::exists(jsonSidecar)) {
			std::string jsonText;
			if (ReadTextFileWithBom(jsonSidecar.string().c_str(), jsonText)) {
				report.jsonSidecarUsed = true;
				report.jsonSidecarPath = jsonSidecar.string();
				jsonHints = ParseImportedNiagaraJsonHints(jsonText);
				signal += " ";
				signal += jsonHints.signal;
				for (const std::string& material : jsonHints.materialRefs) {
					AddUnique(report.materialRefs, material);
				}
				for (const std::string& texture : jsonHints.textureRefs) {
					AddUnique(report.textureRefs, texture);
				}
				for (const std::string& mesh : jsonHints.staticMeshRefs) {
					AddUnique(report.staticMeshRefs, mesh);
				}
				for (const std::string& warning : jsonHints.exportWarnings) {
					AddImportWarning(&report, "Niagara JSON export warning: " + warning);
				}
				for (const std::string& niagaraRef : jsonHints.niagaraRefs) {
					if (ContainsNoCase(niagaraRef, "Renderer")) {
						AddUnique(report.rendererHints, niagaraRef);
					}
					if (ContainsNoCase(niagaraRef, "/Modules/")) {
						AddUnique(report.moduleHints, niagaraRef);
					}
				}
				for (const std::string& dynamicParam : jsonHints.dynamicParameterNames) {
					AddUnique(report.moduleHints, "DynamicParam:" + dynamicParam);
				}
				if (jsonHints.hasSortingHint) {
					AddUnique(report.rendererHints, std::string("Sorting:") + VfxSortModeName(jsonHints.sortMode));
				}
				if (jsonHints.hasDynamicMaterialParameters && jsonHints.dynamicParameterNames.empty()) {
					AddImportWarning(&report, "Niagara JSON references DynamicMaterialParameters, but no readable parameter names were exported; runtime uses conservative emissive/dissolve/distortion defaults.");
				}
				report.materialRefCount = report.materialRefs.size();
				report.textureRefCount = report.textureRefs.size();
				size_t jsonRendererCount = 0;
				jsonRendererCount += jsonHints.hasRibbonRenderer ? 1u : 0u;
				jsonRendererCount += jsonHints.hasSpriteRenderer ? 1u : 0u;
				jsonRendererCount += jsonHints.hasMeshRenderer ? 1u : 0u;
				report.rendererCount = (std::max)(report.rendererCount, jsonRendererCount);
			}
		}

		ImportedNiagaraKind kind = jsonHints.kind != ImportedNiagaraKind::Unknown ? jsonHints.kind : DetectImportedNiagaraKind(sourcePath);
		if (kind == ImportedNiagaraKind::Unknown && jsonHints.hasRibbonRenderer) {
			kind = ImportedNiagaraKind::SlashTrail;
		}
		if (kind == ImportedNiagaraKind::Unknown && report.emitterCount == 0 && report.rendererCount == 0 && !jsonHints.found) {
			return false;
		}

		const ImportedNiagaraElement element = DetectImportedNiagaraElement(signal);
		ImportedNiagaraPalette palette = MakeImportedNiagaraPalette(element);
		if (jsonHints.hasSubUVAnimation && element == ImportedNiagaraElement::Fire) {
			palette.atlasColumns = 8;
			palette.atlasRows = 8;
			palette.atlasFrames = (std::max)(palette.atlasFrames, 64);
		}
		if (jsonHints.hasSubUVAnimation && element == ImportedNiagaraElement::Electric) {
			palette.atlasColumns = 4;
			palette.atlasRows = 4;
			palette.atlasFrames = (std::max)(palette.atlasFrames, 16);
		}
		const ImportedNiagaraKind resolvedKind = kind == ImportedNiagaraKind::Unknown ? ImportedNiagaraKind::SlashTrail : kind;
		VfxColorCurve supportColorCurve = {};
		const bool hasSupportColorCurve = TryLoadSlashSupportColorCurve(slashRoot, sourcePath, element, supportColorCurve);
		const std::string resolvedMeshPath = ResolveSlashStaticMeshPath(slashRoot, jsonHints.staticMeshRefs);
		if (!resolvedMeshPath.empty()) {
			AddUnique(report.staticMeshRefs, resolvedMeshPath);
		}

		outSystem = {};
		outSystem.name = std::filesystem::path(sourcePath).stem().string();
		if (outSystem.name.empty()) {
			outSystem.name = std::string("ImportedNiagara_") + ImportedNiagaraElementName(element);
		}
		outSystem.duration = resolvedKind == ImportedNiagaraKind::Aura ? 1.25f : (resolvedKind == ImportedNiagaraKind::Sword ? 0.82f : 0.72f);
		if (resolvedKind == ImportedNiagaraKind::Aura) {
			outSystem.emitters.push_back(MakeImportedAuraWaveEmitter(palette));
			outSystem.emitters.push_back(MakeImportedSparkEmitter(palette, resolvedKind));
			outSystem.emitters.push_back(MakeImportedSmokeEmitter(palette, resolvedKind));
		}
		else {
			outSystem.emitters.push_back(MakeImportedRibbonEmitter(palette, resolvedKind));
			outSystem.emitters.push_back(MakeImportedRibbonHighlightEmitter(palette, resolvedKind));
			outSystem.emitters.push_back(MakeImportedSpriteEmitter(palette, resolvedKind, element));
			outSystem.emitters.push_back(MakeImportedSparkEmitter(palette, resolvedKind));
			outSystem.emitters.push_back(MakeImportedSmokeEmitter(palette, resolvedKind));
		}
		const bool hasMeshProxyEmitter = std::any_of(outSystem.emitters.begin(), outSystem.emitters.end(), [](const VfxEmitterDesc& emitter) {
			return emitter.shape == VfxParticleShape::MeshProxy;
		});
		if (jsonHints.hasMeshRenderer && !hasMeshProxyEmitter) {
			outSystem.emitters.push_back(MakeImportedMeshParticleEmitter(palette, resolvedKind, element));
		}
		for (VfxEmitterDesc& emitter : outSystem.emitters) {
			// This hints-only importer cannot connect an actual renderer slot to
			// both geometry and material. Keep the reference for reimport but do
			// not substitute a procedural box, including the old empty-path aura.
			if (emitter.shape == VfxParticleShape::MeshProxy) {
				emitter.meshPath = resolvedMeshPath;
				emitter.sourceMaterialCoverage = "unsupported";
				emitter.renderEnabled = false;
				AddImportWarning(&report, emitter.name + ": legacy mesh proxy omitted; no verified renderer geometry/material pair.");
			}
			ApplyImportedMaterialLayers(emitter, element);
			ApplyTextureClassificationToEmitter(emitter, outSystem.name.c_str(), &report);
		}
		const VfxSortMode importedSortMode = DetectImportedSortMode(report, jsonHints);
		for (VfxEmitterDesc& emitter : outSystem.emitters) {
			emitter.sortMode = importedSortMode;
		}
		ApplyImportedJsonHints(outSystem, jsonHints);
		ApplyImportedJsonMaterialTextures(outSystem, jsonHints, slashRoot, element, resolvedKind, &report);
		for (VfxEmitterDesc& emitter : outSystem.emitters) {
			ApplyTextureClassificationToEmitter(emitter, outSystem.name.c_str(), &report);
		}
		if (hasSupportColorCurve) {
			for (VfxEmitterDesc& emitter : outSystem.emitters) {
				if (emitter.material.blendMode == VfxBlendMode::Alpha || emitter.shape == VfxParticleShape::Smoke) {
					emitter.colorOverLife = ScaleColorCurve(supportColorCurve, 0.18f, 0.24f);
				}
				else {
					emitter.colorOverLife = supportColorCurve;
					emitter.material.emissive = (std::max)(emitter.material.emissive, 3.2f);
					emitter.material.bloomScale = (std::max)(emitter.material.bloomScale, 1.15f);
				}
			}
		}
		if (jsonHints.found && !jsonHints.name.empty()) {
			outSystem.name = jsonHints.name;
		}
		report.curveCount = (std::max)(report.curveCount, CountVfxCurves(outSystem));
		AppendEmitterMaterialLayerSummaries(outSystem, &report);
		AppendTextureAuditSummaries(outSystem, &report);
		AppendNiagaraRuntimeCoverageSummaries(jsonHints, outSystem, &report);
		return true;
	}
}

float VfxFloatCurve::Evaluate(float normalizedTime) const {
	if (keys.empty()) {
		return defaultValue;
	}
	const float t = Clamp01(normalizedTime);
	if (t <= keys.front().time) {
		return keys.front().value;
	}
	if (t >= keys.back().time) {
		return keys.back().value;
	}
	for (size_t i = 1; i < keys.size(); ++i) {
		if (t <= keys[i].time) {
			const VfxFloatKey& a = keys[i - 1];
			const VfxFloatKey& b = keys[i];
			const float span = (std::max)(0.0001f, b.time - a.time);
			return Lerp(a.value, b.value, (t - a.time) / span);
		}
	}
	return keys.back().value;
}

XMFLOAT4 VfxColorCurve::Evaluate(float normalizedTime) const {
	if (keys.empty()) {
		return defaultValue;
	}
	const float t = Clamp01(normalizedTime);
	if (t <= keys.front().time) {
		return keys.front().value;
	}
	if (t >= keys.back().time) {
		return keys.back().value;
	}
	for (size_t i = 1; i < keys.size(); ++i) {
		if (t <= keys[i].time) {
			const VfxColorKey& a = keys[i - 1];
			const VfxColorKey& b = keys[i];
			const float span = (std::max)(0.0001f, b.time - a.time);
			return Lerp4(a.value, b.value, (t - a.time) / span);
		}
	}
	return keys.back().value;
}

XMFLOAT2 VfxVector2Curve::Evaluate(float normalizedTime) const {
	if (keys.empty()) {
		return defaultValue;
	}
	const float t = Clamp01(normalizedTime);
	if (t <= keys.front().time) {
		return keys.front().value;
	}
	if (t >= keys.back().time) {
		return keys.back().value;
	}
	for (size_t i = 1; i < keys.size(); ++i) {
		if (t <= keys[i].time) {
			const VfxVector2Key& a = keys[i - 1];
			const VfxVector2Key& b = keys[i];
			const float span = (std::max)(0.0001f, b.time - a.time);
			return Lerp2(a.value, b.value, (t - a.time) / span);
		}
	}
	return keys.back().value;
}

std::string VfxImportReport::Summary() const {
	std::ostringstream stream;
	stream << "objects=" << objectCount
		<< " emitters=" << emitterCount
		<< " renderers=" << rendererCount
		<< " curves=" << curveCount
		<< " materials=" << materialRefCount
		<< " textures=" << textureRefCount
		<< " json=" << (jsonSidecarUsed ? 1 : 0)
		<< " layers=" << materialLayerSummaries.size()
		<< " textureAudit=" << textureAuditSummaries.size()
		<< " coverage=" << runtimeCoverageSummaries.size()
		<< " moduleHints=" << moduleHints.size()
		<< " meshRefs=" << staticMeshRefs.size()
		<< " warnings=" << warnings.size()
		<< " errors=" << errors.size();
	return stream.str();
}

bool LoadVfxSystemFromDxVfx(const char* path, VfxSystemDesc& outSystem, VfxImportReport* report) {
	outSystem = {};
	if (report) {
		*report = {};
		report->sourcePath = path ? path : "";
	}
	std::ifstream file(path ? path : "");
	if (!file.is_open()) {
		if (report) {
			report->errors.push_back("Unable to open dxvfx file.");
		}
		return false;
	}

	VfxEmitterDesc* currentEmitter = nullptr;
	std::set<std::string> sourceKeys;
	std::string line;
	size_t lineNumber = 0;
	while (std::getline(file, line)) {
		++lineNumber;
		const size_t comment = line.find('#');
		if (comment != std::string::npos) {
			line = line.substr(0, comment);
		}
		line = Trim(line);
		if (line.empty()) {
			continue;
		}
		std::istringstream stream(line);
		std::string key;
		stream >> key;
		std::string value;
		std::getline(stream, value);
		value = Trim(value);
		const std::string lowerKey = Lower(key);
		if (lowerKey == "system") {
			outSystem.name = value.empty() ? "UnnamedVfxSystem" : value;
			continue;
		}
		if (lowerKey == "emitter") {
			sourceKeys.clear();
			VfxEmitterDesc emitter = {};
			emitter.name = value.empty() ? "Emitter" : value;
			outSystem.emitters.push_back(emitter);
			currentEmitter = &outSystem.emitters.back();
			continue;
		}
		if (lowerKey == "end") {
			currentEmitter = nullptr;
			continue;
		}
		if(lowerKey.rfind("sourceparticle",0)==0) {
			if(!currentEmitter || !sourceKeys.insert(lowerKey).second || !ReadSourceParticleKey(*currentEmitter,lowerKey,value)) {
				if(report) report->errors.push_back("Invalid source particle channel at line "+std::to_string(lineNumber)+": "+key);
				outSystem={};
				return false;
			}
		} else ApplyDxVfxKey(outSystem, currentEmitter, key, value, report);
		if (report && lowerKey != "duration") {
			report->objectCount = lineNumber;
		}
	}

	if (outSystem.name.empty()) {
		outSystem.name = std::filesystem::path(path ? path : "VfxSystem").stem().string();
	}
	if (outSystem.emitters.empty()) {
		if (report) {
			report->errors.push_back("dxvfx file contains no emitter blocks.");
		}
		return false;
	}
	for(auto& e:outSystem.emitters) {
		const auto& p=e.sourceParticle;
		if((p.spriteSize && e.shape!=VfxParticleShape::TextureAtlas) ||
			(p.meshScale && e.shape!=VfxParticleShape::SourceMesh) ||
			(!p.spriteSize && !p.spriteScaleOverLife.Empty()) || (!p.meshScale && !p.meshScaleOverLife.Empty())) {
			if(report) report->errors.push_back("Source particle channel and renderer do not match: "+e.name);
			outSystem={};
			return false;
		}
		// These two provenance grades describe inspection of a mesh, not its game
		// material. Old comparison DXVFX files explicitly enabled these layers.
		// Enforce this after parsing all keys, independent of filename, tint, or
		// artist-authored opacity. Keep the mesh data for offline inspection.
		if (e.renderEnabled && (e.sourceMaterialCoverage == "authored_directional_reprojection" ||
			e.sourceMaterialCoverage == "geometry_diagnostic_only")) {
			e.renderEnabled = false;
			if (report) report->warnings.push_back("Inspection-only surface omitted from playback: " + e.name);
		}
		// A MeshProxy takes an authored primitive token (e.g. CubeDebris), not
		// a model URI. Legacy graphs supplied paths to the procedural renderer;
		// its name-based selector never actually loaded that model or its slots.
		if (e.renderEnabled && e.shape == VfxParticleShape::MeshProxy &&
			e.meshPath.find_first_of("/\\.:") != std::string::npos) {
			e.renderEnabled = false;
			if (report) report->warnings.push_back("External model cannot be drawn as a MeshProxy: " + e.meshPath);
		}
	}
	// Authored DXVFX is authoritative: a sheet also serves static cells, and a UE
	// renderer may intentionally use a different grid from the filename's hint.
	if (report) {
		report->emitterCount = outSystem.emitters.size();
		for (const VfxEmitterDesc& emitter : outSystem.emitters) {
			if (!emitter.material.texturePath.empty()) {
				AddUnique(report->textureRefs, emitter.material.texturePath);
			}
			if (!emitter.material.noiseTexturePath.empty()) {
				AddUnique(report->textureRefs, emitter.material.noiseTexturePath);
			}
			if (!emitter.material.normalTexturePath.empty()) {
				AddUnique(report->textureRefs, emitter.material.normalTexturePath);
			}
			if (!emitter.material.flowTexturePath.empty()) {
				AddUnique(report->textureRefs, emitter.material.flowTexturePath);
			}
			if (!emitter.colorOverLife.Empty()) {
				++report->curveCount;
			}
			if (!emitter.sizeOverLife.Empty()) {
				++report->curveCount;
			}
			report->curveCount+=!emitter.sourceParticle.spriteScaleOverLife.Empty();
			report->curveCount+=!emitter.sourceParticle.meshScaleOverLife.Empty();
			if (!emitter.emissiveOverLife.Empty()) {
				++report->curveCount;
			}
			if (!emitter.dissolveOverLife.Empty()) {
				++report->curveCount;
			}
			if (!emitter.distortionOverLife.Empty()) {
				++report->curveCount;
			}
			if (!emitter.uvScrollOverLife.Empty()) {
				++report->curveCount;
			}
		}
		report->textureRefCount = report->textureRefs.size();
		AppendEmitterMaterialLayerSummaries(outSystem, report);
		AppendTextureAuditSummaries(outSystem, report);
	}
	return true;
}

bool MakeSourceMeshComparison(VfxSystemDesc& system,VfxImportReport& report,bool geometryOnly) {
	NiagaraLocal::Registry registry(report.warnings);
	size_t changed=0;
	for(auto& e:system.emitters) {
		if(e.shape!=VfxParticleShape::SourceMesh || e.renderEnabled || e.meshPath.empty()) {
			if(geometryOnly) e.renderEnabled=false;
			continue;
		}
		const auto sourceMaterial=e.material.name;
		if(!geometryOnly) {
			if(e.sourceMeshMaterialSlots.size()!=1 || e.sourceMeshMaterialSlots[0]!="OverrideMaterials(0)="+sourceMaterial) continue;
			const auto* s=registry.Reprojected(sourceMaterial,e.meshPath);
			if(!s) continue;
			e.material={};
			e.material.name=sourceMaterial;
			e.material.texturePath=NiagaraLocal::Blob(s->sha,false);
			e.meshPath=NiagaraLocal::Blob(s->rebakedMesh,true);
			e.material.materialFlags=VfxMaterialDesc::StaticUnlitBaseColor | VfxMaterialDesc::SourceOpaque;
			e.sourceMaterialCoverage="authored_directional_reprojection";
		} else {
			e.material={};
			e.material.name=sourceMaterial;
			e.sourceMaterialCoverage="geometry_diagnostic_only";
			e.sourceParticle={}; // diagnostic inspects a single neutral rest mesh, never claim source instance dimensions
			e.burstCount=1; e.spawnRate=0; e.lifetimeMin=e.lifetimeMax=1;
			e.velocityMin=e.velocityMax=e.gravity=e.drag=0; e.localOffset={}; e.localJitter={};
			e.meshScale=1; e.meshSpin=0; e.meshRandomYaw=false; e.moduleFlags=0;
			e.sizeOverLife={}; e.startSize=e.endSize=1;
		}
		e.material.bloomScale=0;
		e.material.atlasColumns=e.material.atlasRows=1;
		e.material.blendMode=VfxBlendMode::Alpha;
		e.colorOverLife.keys={{0,{1,1,1,1}},{1,{1,1,1,1}}};
		e.moduleFlags &= ~VfxEmitterModule_DynamicMaterial;
		e.emissiveOverLife={}; e.dissolveOverLife={}; e.distortionOverLife={}; e.uvScrollOverLife={};
		e.renderEnabled=true; ++changed;
	}
	if(!changed) {report.errors.push_back("No eligible source mesh with validated comparison resources."); return false;}
	system.name+=geometryOnly?"_geometry_only":"_reprojected";
	report.warnings.push_back(geometryOnly?"Geometry inspection only, no source material drawn.":
		"Opt-in directional static rebake onto the selected mesh; retains available source particle channels, not the original shader.");
	return true;
}

bool WriteVfxSystemToDxVfx(const char* path, const VfxSystemDesc& system, VfxImportReport* report) {
	if (report && report->sourcePath.empty()) {
		report->sourcePath = path ? path : "";
	}
	std::ofstream file(path ? path : "");
	if (!file.is_open()) {
		if (report) {
			report->errors.push_back("Unable to write dxvfx file.");
		}
		return false;
	}
	file << "system " << (system.name.empty() ? "ImportedT3D" : system.name) << "\n";
	file << "duration " << system.duration << "\n\n";
	for (const VfxEmitterDesc& emitter : system.emitters) {
		file << "emitter " << (emitter.name.empty() ? "Emitter" : emitter.name) << "\n";
		if (!emitter.renderEnabled) file << "renderEnabled 0\n";
		if (!emitter.sourceRenderer.empty()) file << "sourceRenderer " << emitter.sourceRenderer << "\n";
		if (!emitter.sourceMaterialCoverage.empty()) file << "sourceMaterialCoverage " << emitter.sourceMaterialCoverage << "\n";
		if (!emitter.sourceColorCoverage.empty()) file << "sourceColorCoverage " << emitter.sourceColorCoverage << "\n";
		if (emitter.material.materialFlags & VfxMaterialDesc::SourceAlphaMask)
			file << "sourceAlphaCutoff " << emitter.material.sourceAlphaCutoff << "\n";
		for (const auto& s:emitter.sourceMeshSlots) file << "sourceMeshSlot " << s << "\n";
		for (const auto& s:emitter.sourceMeshMaterialSlots) file << "sourceMeshMaterialSlot " << s << "\n";
		if (!emitter.material.name.empty()) file << "sourceMaterial " << emitter.material.name << "\n";
		file << "renderer " << VfxParticleShapeName(emitter.shape) << "\n";
		file << "blend " << VfxBlendModeName(emitter.material.blendMode) << "\n";
		file << "facing " << VfxFacingModeName(emitter.facingMode) << "\n";
		file << "sortMode " << VfxSortModeName(emitter.sortMode) << "\n";
		if (!emitter.material.texturePath.empty()) {
			file << "texture " << emitter.material.texturePath << "\n";
		}
		if (!emitter.material.noiseTexturePath.empty()) {
			file << "noiseTexture " << emitter.material.noiseTexturePath << "\n";
		}
		if (!emitter.material.normalTexturePath.empty()) {
			file << "normalTexture " << emitter.material.normalTexturePath << "\n";
		}
		if (!emitter.material.flowTexturePath.empty()) {
			file << "flowTexture " << emitter.material.flowTexturePath << "\n";
		}
		file << "atlas " << emitter.material.atlasColumns << " " << emitter.material.atlasRows << " " << emitter.material.atlasIndex << "\n";
		file << "burst " << emitter.burstCount << "\n";
		if (emitter.spawnRate > 0.0f) {
			file << "spawnRate " << emitter.spawnRate << "\n";
		}
		if (emitter.duration > 0.0f) {
			file << "duration " << emitter.duration << "\n";
		}
		file << "lifetime " << emitter.lifetimeMin << " " << emitter.lifetimeMax << "\n";
		file << "velocity " << emitter.velocityMin << " " << emitter.velocityMax << "\n";
		file << "velocityCone " << emitter.velocityConeDeg << "\n";
		file << "gravity " << emitter.gravity << "\n";
		file << "drag " << emitter.drag << "\n";
		if(!emitter.sourceParticle.spriteSize && !emitter.sourceParticle.meshScale) {
			file << "size " << emitter.startSize << " " << emitter.endSize << "\n";
			file << "aspect " << emitter.aspectRatio << "\n";
		}
		file << "emissive " << emitter.material.emissive << "\n";
		file << "bloom " << emitter.material.bloomScale << "\n";
		file << "softness " << emitter.material.softness << "\n";
		if (emitter.moduleFlags != VfxEmitterModule_None) {
			file << "moduleFlags " << emitter.moduleFlags << "\n";
		}
		if ((emitter.moduleFlags & VfxEmitterModule_CurlNoise) != 0) {
			file << "curlNoise " << emitter.curlNoiseStrength << " " << emitter.curlNoiseFrequency << "\n";
		}
		if ((emitter.moduleFlags & VfxEmitterModule_Vortex) != 0) {
			file << "vortex " << emitter.vortexStrength << " " << emitter.vortexRadius << "\n";
		}
		if ((emitter.moduleFlags & VfxEmitterModule_Orbit) != 0) {
			file << "orbit " << emitter.orbitStrength << "\n";
		}
		if ((emitter.moduleFlags & VfxEmitterModule_DynamicMaterial) != 0) {
			file << "dynamicMaterial " << emitter.dynamicMaterialScale << "\n";
		}
		if (emitter.material.noiseScale != 2.0f) {
			file << "noiseScale " << emitter.material.noiseScale << "\n";
		}
		if (emitter.material.dissolveStrength > 0.0f) {
			file << "dissolve " << emitter.material.dissolveStrength << "\n";
		}
		if (emitter.material.distortionStrength > 0.0f) {
			file << "distortion " << emitter.material.distortionStrength << "\n";
		}
		if (std::abs(emitter.material.uvScroll.x) > 0.0f || std::abs(emitter.material.uvScroll.y) > 0.0f) {
			file << "uvScroll " << emitter.material.uvScroll.x << " " << emitter.material.uvScroll.y << "\n";
		}
		if (emitter.material.materialFlags != 0) {
			file << "materialFlags " << emitter.material.materialFlags << "\n";
		}
		if (std::abs(emitter.angularVelocity) > 0.0f) {
			file << "angularVelocity " << emitter.angularVelocity << "\n";
		}
		if (emitter.material.depthFade > 0.0f) {
			file << "depthFade " << emitter.material.depthFade << "\n";
		}
		if (emitter.shape == VfxParticleShape::Ribbon || emitter.ribbonSegments > 1) {
			file << "ribbonSegments " << emitter.ribbonSegments << "\n";
			file << "ribbonLength " << emitter.ribbonLength << "\n";
			file << "ribbonTaper " << emitter.ribbonTaper << "\n";
			file << "ribbonArc " << emitter.ribbonArc << "\n";
			file << "ribbonNoise " << emitter.ribbonNoise << "\n";
			file << "ribbonUvScale " << emitter.ribbonUvScale << "\n";
			if (emitter.beamMode || emitter.beamLength > 0.0f) {
				file << "beamMode " << (emitter.beamMode ? 1 : 0) << "\n";
				file << "beamLength " << emitter.beamLength << "\n";
				file << "beamTangent " << emitter.beamTangentStrength << "\n";
				file << "beamJitter " << emitter.beamEndpointJitter << "\n";
			}
		}
		if (emitter.shape == VfxParticleShape::MeshProxy || !emitter.meshPath.empty()) {
			if (!emitter.meshPath.empty()) {
				file << "meshPath " << emitter.meshPath << "\n";
			}
			file << "meshScale " << emitter.meshScale << "\n";
			file << "meshSpin " << emitter.meshSpin << "\n";
			file << "meshRandomYaw " << (emitter.meshRandomYaw ? 1 : 0) << "\n";
		}
		if (emitter.atlasFrameCount > 1 || emitter.flipbookFps > 0.0f || emitter.flipbookRandomStart) {
			file << "atlasFrameCount " << emitter.atlasFrameCount << "\n";
			file << "flipbookFps " << emitter.flipbookFps << "\n";
			file << "flipbookRandomStart " << (emitter.flipbookRandomStart ? 1 : 0) << "\n";
		}
		file << "offset " << emitter.localOffset.x << " " << emitter.localOffset.y << " " << emitter.localOffset.z << "\n";
		file << "jitter " << emitter.localJitter.x << " " << emitter.localJitter.y << " " << emitter.localJitter.z << "\n";
		if (!emitter.sizeOverLife.Empty()) {
			file << "sizeOverLife";
			for (const VfxFloatKey& key : emitter.sizeOverLife.keys) {
				file << " " << key.time << " " << key.value;
			}
			file << "\n";
		}
		if (!emitter.colorOverLife.Empty()) {
			file << "colorOverLife";
			for (const VfxColorKey& key : emitter.colorOverLife.keys) {
				file << " " << key.time
					<< " " << key.value.x
					<< " " << key.value.y
					<< " " << key.value.z
					<< " " << key.value.w;
			}
			file << "\n";
		}
		if (!emitter.emissiveOverLife.Empty()) {
			file << "emissiveOverLife";
			for (const VfxFloatKey& key : emitter.emissiveOverLife.keys) {
				file << " " << key.time << " " << key.value;
			}
			file << "\n";
		}
		if (!emitter.dissolveOverLife.Empty()) {
			file << "dissolveOverLife";
			for (const VfxFloatKey& key : emitter.dissolveOverLife.keys) {
				file << " " << key.time << " " << key.value;
			}
			file << "\n";
		}
		if (!emitter.distortionOverLife.Empty()) {
			file << "distortionOverLife";
			for (const VfxFloatKey& key : emitter.distortionOverLife.keys) {
				file << " " << key.time << " " << key.value;
			}
			file << "\n";
		}
		if (!emitter.uvScrollOverLife.Empty()) {
			file << "uvScrollOverLife";
			for (const VfxVector2Key& key : emitter.uvScrollOverLife.keys) {
				file << " " << key.time << " " << key.value.x << " " << key.value.y;
			}
			file << "\n";
		}
		const auto& p=emitter.sourceParticle;
		if(p.spriteSize || p.meshScale || p.emission || p.lifetime) {
			const auto oldPrecision=file.precision(std::numeric_limits<float>::max_digits10);
			if(p.spriteSize) {
				file<<"sourceParticleSprite "<<p.uniformRandom<<' '<<p.spriteA.x<<' '<<p.spriteA.y
					<<' '<<p.spriteB.x<<' '<<p.spriteB.y<<"\n";
				if(!p.spriteScaleOverLife.Empty()) {
					file<<"sourceParticleSpriteCurve";
					for(const auto& k:p.spriteScaleOverLife.keys) file<<' '<<k.time<<' '<<k.value.x<<' '<<k.value.y;
					file<<"\n";
				}
			}
			if(p.meshScale) {
				file<<"sourceParticleMesh "<<p.uniformRandom<<' '<<p.meshA.x<<' '<<p.meshA.y<<' '<<p.meshA.z
					<<' '<<p.meshB.x<<' '<<p.meshB.y<<' '<<p.meshB.z<<"\n";
				if(!p.meshScaleOverLife.Empty()) {
					file<<"sourceParticleMeshCurve";
					for(const auto& k:p.meshScaleOverLife.keys) file<<' '<<k.time<<' '<<k.value.x<<' '<<k.value.y<<' '<<k.value.z;
					file<<"\n";
				}
			}
			if(p.spriteSize || p.meshScale)
				file<<"sourceParticleUpdate "<<p.updateRandomA.x<<' '<<p.updateRandomA.y<<' '<<p.updateRandomA.z
					<<' '<<p.updateRandomB.x<<' '<<p.updateRandomB.y<<' '<<p.updateRandomB.z<<"\n";
			if(p.emission) file<<"sourceParticleEmission "<<p.infinite<<' '<<emitter.burstCount<<' '<<emitter.spawnRate<<' '<<emitter.duration<<"\n";
			if(p.lifetime) file<<"sourceParticleLifetime "<<emitter.lifetimeMin<<' '<<emitter.lifetimeMax<<"\n";
			file.precision(oldPrecision);
		}
		file << "end\n\n";
	}
	file.close();
	if (!file && report) report->errors.push_back("Unable to finish writing dxvfx output.");
	return !file.fail();
}

bool WriteNewVfxImportPreview(const char* path, const VfxSystemDesc& system, VfxImportReport& report) {
	const std::filesystem::path dst = path ? path : "";
	if (report.sourcePath.empty()) report.sourcePath = dst.string();
	std::error_code ec;
	if (Lower(dst.extension().string()) != ".dxvfx" || std::filesystem::exists(dst,ec) || ec) {
		report.errors.push_back("Preview requires a new .dxvfx path: " + dst.string());
		return false;
	}
	const auto now=std::chrono::steady_clock::now().time_since_epoch().count();
	std::filesystem::path stage;
	for(int i=0;i<8;++i) {
		const auto candidate=dst.parent_path()/(".niagara-stage-"+std::to_string(now)+"-"+std::to_string(i));
		if (std::filesystem::create_directory(candidate,ec)) { stage=candidate; break; }
		if (ec && ec!=std::errc::file_exists) break;
	}
	if (stage.empty()) { report.errors.push_back("Cannot stage preview beside destination."); return false; }
	const auto staged=stage/"effect.dxvfx";
	bool written=WriteVfxSystemToDxVfx(staged.string().c_str(),system,&report);
	// copy_file(none) fails if another producer published the name *after* preflight.
	if (written && !std::filesystem::copy_file(staged,dst,std::filesystem::copy_options::none,ec)) {
		report.errors.push_back("Cannot publish preview without overwriting: "+dst.string()+" ("+ec.message()+")");
		written=false;
	}
	std::filesystem::remove(staged,ec);
	if (ec) report.warnings.push_back("Could not clean staged preview: "+staged.string());
	std::filesystem::remove(stage,ec);
	if (ec) report.warnings.push_back("Could not clean staging directory: "+stage.string());
	return written;
}

bool ImportVfxSystemFromT3D(const char* path, VfxSystemDesc& outSystem, VfxImportReport* report) {
	outSystem = {};
	VfxImportReport localReport = {};
	VfxImportReport& activeReport = report ? *report : localReport;
	activeReport = {};
	activeReport.sourcePath = path ? path : "";
	std::string t3dText;
	if (!ReadTextFileWithBom(path, t3dText)) {
		activeReport.errors.push_back("Unable to open T3D file.");
		return false;
	}

	outSystem.name = std::filesystem::path(path).stem().string();
	outSystem.duration = 0.65f;
	std::istringstream file(t3dText);
	std::string line;
	NiagaraT3d::Source source;
	while (std::getline(file, line)) {
		line = Trim(line);
		if (line.empty()) {
			continue;
		}
		source.Feed(line);
		if (ContainsNoCase(line, "Begin Object") || ContainsNoCase(line, "Begin Actor")) {
			++activeReport.objectCount;
			if (HasEmitterLikeName(line)) {
				++activeReport.emitterCount;
			}
			if (ContainsNoCase(line, "Renderer")) {
				++activeReport.rendererCount;
			}
		}
		if (ContainsNoCase(line, "Material") || ContainsNoCase(line, "M_") || ContainsNoCase(line, "MI_")) {
			const std::string pathRef = ExtractQuotedPath(line);
			if (!pathRef.empty()) {
				AddUnique(activeReport.materialRefs, pathRef);
			}
		}
		if (ContainsNoCase(line, "Texture") ||
			ContainsNoCase(line, ".png") ||
			ContainsNoCase(line, ".dds") ||
			ContainsNoCase(line, ".tga")) {
			std::string pathRef = ExtractQuotedPath(line);
			if (pathRef.empty()) {
				pathRef = ExtractPropertyValue(line);
			}
			AddUnique(activeReport.textureRefs, pathRef);
		}
		if (ContainsNoCase(line, "RichCurve") ||
			ContainsNoCase(line, "FloatCurve") ||
			ContainsNoCase(line, "ColorCurve") ||
			ContainsNoCase(line, "LinearColor")) {
			++activeReport.curveCount;
		}
		if (ContainsNoCase(line, "SortMode") ||
			ContainsNoCase(line, "CustomSortingBinding") ||
			ContainsNoCase(line, "NormalizedAge")) {
			const std::string sortValue = ExtractPropertyValue(line);
			AddUnique(activeReport.rendererHints, "Sorting:" + (sortValue.empty() ? line : sortValue));
		}
	}
	activeReport.materialRefCount = activeReport.materialRefs.size();
	activeReport.textureRefCount = activeReport.textureRefs.size();

	VfxColorCurve importedColorCurve = {};
	if (source.malformed || !source.stack.empty() || activeReport.objectCount == 0) {
		activeReport.errors.push_back("Invalid or incomplete T3D object hierarchy; no preview generated.");
		return false;
	}
	if (!source.system && (ContainsNoCase(t3dText, "CurveLinearColor") || ContainsNoCase(activeReport.sourcePath, "CC_")) &&
		ParseUnrealLinearColorCurve(t3dText, importedColorCurve) &&
		BuildColorCurvePreviewSystem(path, importedColorCurve, outSystem)) {
		activeReport.curveCount = (std::max)(activeReport.curveCount, importedColorCurve.keys.size());
		activeReport.emitterCount = outSystem.emitters.size();
		return true;
	}

	if (BuildImportedNiagaraTemplate(path, activeReport, outSystem, source)) {
		if (activeReport.objectCount == 0 && activeReport.rendererCount == 0 && activeReport.materialRefCount == 0) {
			activeReport.warnings.push_back("No T3D object blocks were detected, but a Niagara-style template was generated from the file name and JSON/material hints.");
		}
		activeReport.curveCount = (std::max)(activeReport.curveCount, CountVfxCurves(outSystem));
	}
	else {
		if (source.system || activeReport.HasErrors()) return false;
		if (activeReport.objectCount == 0) {
			activeReport.warnings.push_back("No T3D object blocks found. Treating text as parameter notes and generating a fallback emitter.");
		}
		if (activeReport.emitterCount == 0) {
			activeReport.warnings.push_back("No explicit Niagara emitter was found. Generated a fallback emitter that should be hand-tuned from the import report.");
		}
		if (activeReport.curveCount == 0) {
			activeReport.warnings.push_back("No curve keys found. Color/size curves use a readable default template.");
		}
		outSystem.emitters.push_back(MakeFallbackEmitterFromT3D(activeReport));
	}
	activeReport.emitterCount = (std::max)(activeReport.emitterCount, outSystem.emitters.size());
	return true;
}

VfxImportDirectorySummary ImportVfxSystemsFromT3DDirectory(const char* directory, const char* importedDirectory, bool writeDxVfx) {
	VfxImportDirectorySummary summary = {};
	const std::filesystem::path dir = directory && directory[0] ? std::filesystem::path(directory) : std::filesystem::path("Res/Effects/T3D");
	if (!std::filesystem::exists(dir)) {
		return summary;
	}
	if (writeDxVfx && importedDirectory && importedDirectory[0]) {
		std::error_code ec;
		std::filesystem::create_directories(importedDirectory, ec);
	}
	std::vector<std::filesystem::path> entries;
	std::map<std::string,size_t> nameCounts;
	for (const std::filesystem::directory_entry& entry : std::filesystem::recursive_directory_iterator(dir)) {
		if (!entry.is_regular_file() || Lower(entry.path().extension().string()) != ".t3d") {
			continue;
		}
		entries.push_back(entry.path());
		++nameCounts[Lower(entry.path().stem().string())];
	}
	std::sort(entries.begin(),entries.end());
	for (const auto& entry : entries) {
		++summary.filesScanned;
		VfxSystemDesc system = {};
		VfxImportReport report = {};
		const bool writing=writeDxVfx && importedDirectory && importedDirectory[0];
		if (writing && nameCounts[Lower(entry.stem().string())]>1) {
			report.sourcePath=entry.string();
			report.errors.push_back("Duplicate output filename in the batch; neither package was overwritten.");
		} else if (ImportVfxSystemFromT3D(entry.string().c_str(), system, &report)) {
			const auto outPath=std::filesystem::path(importedDirectory ? importedDirectory : "") / (entry.stem().string()+".dxvfx");
			if (!writing || WriteNewVfxImportPreview(outPath.string().c_str(),system,report)) ++summary.filesImported;
		}
		summary.reports.push_back(report);
	}
	return summary;
}

const char* VfxParticleShapeName(VfxParticleShape shape) {
	switch (shape) {
	case VfxParticleShape::SoftDisc: return "SoftDisc";
	case VfxParticleShape::Spark: return "Spark";
	case VfxParticleShape::Smoke: return "Smoke";
	case VfxParticleShape::Ring: return "Ring";
	case VfxParticleShape::Slash: return "Slash";
	case VfxParticleShape::TextureAtlas: return "TextureAtlas";
	case VfxParticleShape::Ribbon: return "Ribbon";
	case VfxParticleShape::MeshProxy: return "MeshProxy";
	case VfxParticleShape::SourceMesh: return "SourceMesh";
	default: return "Unknown";
	}
}

const char* VfxBlendModeName(VfxBlendMode mode) {
	switch (mode) {
	case VfxBlendMode::Additive: return "Additive";
	case VfxBlendMode::Alpha: return "Alpha";
	case VfxBlendMode::Premultiplied: return "Premultiplied";
	default: return "Unknown";
	}
}

const char* VfxFacingModeName(VfxFacingMode mode) {
	switch (mode) {
	case VfxFacingMode::CameraBillboard: return "CameraBillboard";
	case VfxFacingMode::WorldPlane: return "WorldPlane";
	default: return "Unknown";
	}
}

const char* VfxSortModeName(VfxSortMode mode) {
	switch (mode) {
	case VfxSortMode::None: return "None";
	case VfxSortMode::DepthBackToFront: return "DepthBackToFront";
	case VfxSortMode::AgeAscending: return "AgeAscending";
	case VfxSortMode::AgeDescending: return "AgeDescending";
	default: return "Unknown";
	}
}
