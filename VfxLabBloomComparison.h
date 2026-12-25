#pragma once

// Diagnostic clock only for the isolated, visible VFX editor. Keep drawing
// the very same particles, camera and exposure for two post-process passes.
// No fixed-step/slow-motion or bloom override enters ordinary gameplay.
struct VfxLabBloomComparison {
	unsigned step = 0, target = 0;
	ULONGLONG next = 0;
	bool originalBloom = false, on = false;
	uint64_t gpuBirths = 0;
	std::string request;
	void Begin(const std::string& id) {
		static const int sample = GetEnvironmentInt(L"DX12_EDITOR_VFX_BLOOM_COMPARE_TICK", 0);
		if (sample < 1 || sample > 120 || !GetEnvironmentFlag(L"DX12_DISABLE_ISEKAI_SANDBOX", false) ||
			GetEnvironmentFlag(L"DX12_GAMEPLAY_DEMO", false) || target) return;
		originalBloom = GetDebugRuntimeSettings().postBloomEnabled;
		GetDebugRuntimeSettings().postBloomEnabled = false;
		step = 0; on = false; next = 0; gpuBirths = 0; target = static_cast<unsigned>(sample); request = id;
	}
	void Observe(const EffectsSystem& effects) {
		if (!target || next) return;
		for (const auto& b : effects.GetGpuSpawnBatches()) gpuBirths += b.count;
		if (step != target) return;
		printf("[VfxLabBirths] %s tick=%u gpuSubmitted=%llu surfacesAlive=%zu\n",request.c_str(),step,
			static_cast<unsigned long long>(gpuBirths),effects.GetSourceSurfaces().size());
		for (const auto& p : effects.GetSourceSurfaces()) {
			const auto s = p.DrawScale(std::clamp(p.age / p.lifetime,0.f,1.f));
			printf("[VfxLabSurface] %s emitter=%u mesh=%u native=%u age=%.6f life=%.6f birth=%.6f,%.6f,%.6f drawn=%.6f,%.6f,%.6f\n",
				request.c_str(),p.emitterIndex,p.mesh?1u:0u,p.nativeDimensions?1u:0u,p.age,p.lifetime,
				p.sourceBirth.x,p.sourceBirth.y,p.sourceBirth.z,s.x,s.y,s.z);
		}
		fflush(stdout);
	}
	float Advance(float ordinaryDt, uint64_t frame) {
		if (!target) return ordinaryDt;
		if (step < target) { ++step; return 1.0f / 60.0f; }
		const auto now = GetTickCount64();
		if (!next || now >= next) {
			const bool release = on;
			if (next) on = true;
			auto& settings = GetDebugRuntimeSettings();
			settings.postBloomEnabled = release ? originalBloom : on;
			printf("[VfxLabSample] %s %s tick=%u frame=%llu bloom=%u exposure=%.5f strength=%.5f\n",
				request.c_str(), release ? "released" : on ? "on" : "off", step, static_cast<unsigned long long>(frame),
				settings.postBloomEnabled ? 1u : 0u, settings.postToneExposure, settings.postBloomStrength);
			fflush(stdout);
			if (release) { target = 0; return ordinaryDt; }
			next = now + 3000;
		}
		return 0.0f;
	}
};
