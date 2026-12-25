/*
Persistent GPU-driven VFX particle pool.

Pass 0 initializes/recycles counters and indirect draw records.
Pass 1 consumes dead slots and appends newly spawned particles.
Pass 2 updates the alive list, returns expired slots to the dead list,
       builds render instances, and writes ExecuteIndirect arguments.

The CPU uploads only one-frame spawn records. No living particle is copied
back to the CPU or rebuilt there after its spawn frame.
*/

struct GpuEffectParticle {
	float4 positionAge;
	float4 ribbonEndReserved;
	float4 velocityLifetime;
	float4 colorBase;
	float4 colorStart;
	float4 colorMid;
	float4 colorEnd;
	float4 sizeParams;
	float4 curveTimes;
	float4 physicsParams;
	float4 geometryParams;
	float4 materialParams;
	float4 emissiveCurve;
	float4 dissolveCurve;
	float4 distortionCurve;
	float4 uvStartMid;
	float4 uvEndCurrent;
	float4 moduleOriginPhase;
	float4 moduleParams0;
	float4 moduleParams1;
	float4 moduleParams2;
	float4 axisRight;
	float4 axisUp;
	uint4 atlasMaterial0;
	uint4 atlasMaterial1;
	uint4 topology0;
	uint4 topology1;
	uint4 identity;
};

struct GpuEffectSpawnCommand {
	GpuEffectParticle particle;
	float4 origin;
	float4 tangent;
	float4 normal;
	float4 forward;
	float4 localOffset;
	float4 localJitter;
	float4 velocityCoverage;
	float4 coverageParams;
	uint4 dispatchParams; // first particle, count, seed, flags
};

struct EffectInstance {
	float3 origin;
	float3 axisRight;
	float3 axisUp;
	float3 axisForward;
	float4 drawParams;
	float4 color;
	float4 colorEnd;
	float4 params;
	float4 params2;
	float4 params3;
	float4 params4;
	float4 params5;
	float4 params6;
};

cbuffer EffectsGpuParticleConstants : register(b0) {
	float4x4 ProjectionMatrix;
	float4x4 ViewMatrix;
	float4 CameraRight;
	float4 CameraUp;
	float4 CameraForward;
	float4 CameraPosition;
	float4 ViewportParams; // width, height, projection scale, delta time
	float4 TuningParams;   // HDR boost, alpha boost, far LOD start, alpha radius target
	uint4 Counts;          // pool capacity, spawn command count, frame index, frustum enabled
	uint4 SpawnInfo;       // total spawn particles, full-fidelity profile enabled
};

cbuffer EffectsGpuParticlePassConstants : register(b1) {
	uint PassKind;
	uint InitializePool;
	uint ReadAliveIndex;
	uint WriteAliveIndex;
};

StructuredBuffer<GpuEffectSpawnCommand> gSpawnCommands : register(t0);
// Optional renderer-native Niagara sprite programs; immutable, shared by all particles.
StructuredBuffer<float4> gSourceSpritePrograms : register(t1);
RWStructuredBuffer<GpuEffectParticle> gParticlePool : register(u0);
RWStructuredBuffer<uint> gAliveA : register(u1);
RWStructuredBuffer<uint> gAliveB : register(u2);
RWStructuredBuffer<uint> gDeadList : register(u3);
RWByteAddressBuffer gCounters : register(u4);
RWStructuredBuffer<EffectInstance> gOutputInstances : register(u5);
RWByteAddressBuffer gIndirectArgs : register(u6);

static const uint kDeadCountOffset = 0u;
static const uint kAliveACountOffset = 4u;
static const uint kAliveBCountOffset = 8u;
static const uint kInitializedOffset = 12u;
static const uint kSpawnDroppedOffset = 16u;
static const uint kVisibleDroppedOffset = 20u;
static const uint kAlphaBucketCount = 8u;
static const uint kDrawGroupCount = 18u;

float3 SafeNormalize(float3 value, float3 fallbackValue) {
	float lengthSquared = dot(value, value);
	return lengthSquared > 1.0e-8f ? value * rsqrt(lengthSquared) : fallbackValue;
}

float Hash01(uint value) {
	value ^= value >> 16u;
	value *= 0x7feb352du;
	value ^= value >> 15u;
	value *= 0x846ca68bu;
	value ^= value >> 16u;
	return (float)(value & 0x00ffffffu) / 16777216.0f;
}

float2 SourceSpriteAgeScale(uint program, uint keyCount, float t) {
	float2 result=float2(1,1);
	if (keyCount != 0u) {
		uint begin = program+3u, last = begin+keyCount-1u;
		while (last-begin>1u) {
			uint i=begin+(last-begin)/2u;
			if (t<gSourceSpritePrograms[i].x) last=i; else begin=i;
		}
		float4 a=gSourceSpritePrograms[begin], b=gSourceSpritePrograms[last];
		result=lerp(a.yz,b.yz,saturate((t-a.x)/max(1e-8f,b.x-a.x)));
	}
	return result;
}

float3 RandomDirectionInCone(uint seed, float3 axis, float maxAngleRadians) {
	float3 forward = SafeNormalize(axis, float3(0.0f, 1.0f, 0.0f));
	float3 tangent = abs(forward.y) < 0.92f
		? SafeNormalize(float3(forward.z, 0.0f, -forward.x), float3(1.0f, 0.0f, 0.0f))
		: float3(1.0f, 0.0f, 0.0f);
	float3 bitangent = SafeNormalize(cross(forward, tangent), float3(0.0f, 0.0f, 1.0f));
	float angle = clamp(maxAngleRadians, 0.0f, 3.14159265f);
	float minimumCosTheta = cos(angle);
	float cosTheta = 1.0f - Hash01(seed ^ 0x9e3779b9u) * (1.0f - minimumCosTheta);
	float sinTheta = sqrt(max(0.0f, 1.0f - cosTheta * cosTheta));
	float azimuth = Hash01(seed ^ 0x85ebca6bu) * 6.28318531f;
	return SafeNormalize(
		forward * cosTheta + tangent * cos(azimuth) * sinTheta + bitangent * sin(azimuth) * sinTheta,
		forward);
}

float WaveNoise(float x, float y, float z, float seed) {
	float a = sin(x * 1.618f + y * 0.733f + z * 2.071f + seed * 0.017f);
	float b = sin(x * -0.419f + y * 2.311f + z * 0.977f + seed * 0.031f);
	float c = sin(x * 2.073f + y * -1.171f + z * 0.533f + seed * 0.047f);
	return (a + b * 0.7f + c * 0.45f) * 0.465f;
}

float EvaluateThreePointFloat(float startValue, float midValue, float endValue, float midTime, float t) {
	midTime = clamp(midTime, 0.001f, 0.999f);
	return t <= midTime
		? lerp(startValue, midValue, t / midTime)
		: lerp(midValue, endValue, (t - midTime) / (1.0f - midTime));
}

float4 EvaluateThreePointColor(float4 startValue, float4 midValue, float4 endValue, float midTime, float t) {
	midTime = clamp(midTime, 0.001f, 0.999f);
	return t <= midTime
		? lerp(startValue, midValue, t / midTime)
		: lerp(midValue, endValue, (t - midTime) / (1.0f - midTime));
}

float2 EvaluateThreePointVector2(float2 startValue, float2 midValue, float2 endValue, float midTime, float t) {
	midTime = clamp(midTime, 0.001f, 0.999f);
	return t <= midTime
		? lerp(startValue, midValue, t / midTime)
		: lerp(midValue, endValue, (t - midTime) / (1.0f - midTime));
}

bool TryConsumeDeadSlot(out uint slotIndex) {
	[loop]
	for (uint attempt = 0u; attempt < 128u; ++attempt) {
		uint deadCount = gCounters.Load(kDeadCountOffset);
		if (deadCount == 0u) {
			slotIndex = 0u;
			return false;
		}
		uint observed = 0u;
		gCounters.InterlockedCompareExchange(kDeadCountOffset, deadCount, deadCount - 1u, observed);
		if (observed == deadCount) {
			slotIndex = gDeadList[deadCount - 1u];
			return true;
		}
	}
	slotIndex = 0u;
	return false;
}

bool TryReserveRawCounter(uint byteOffset, uint limit, out uint localIndex) {
	[loop]
	for (uint attempt = 0u; attempt < 128u; ++attempt) {
		uint count = gIndirectArgs.Load(byteOffset);
		if (count >= limit) {
			localIndex = 0u;
			return false;
		}
		uint observed = 0u;
		gIndirectArgs.InterlockedCompareExchange(byteOffset, count, count + 1u, observed);
		if (observed == count) {
			localIndex = count;
			return true;
		}
	}
	localIndex = 0u;
	return false;
}

void AppendAlive(uint listIndex, uint particleIndex) {
	uint counterOffset = listIndex == 0u ? kAliveACountOffset : kAliveBCountOffset;
	uint outputIndex = 0u;
	gCounters.InterlockedAdd(counterOffset, 1u, outputIndex);
	if (outputIndex < Counts.x) {
		if (listIndex == 0u) {
			gAliveA[outputIndex] = particleIndex;
		}
		else {
			gAliveB[outputIndex] = particleIndex;
		}
	}
}

uint GetAliveParticleIndex(uint listIndex, uint aliveIndex) {
	return listIndex == 0u ? gAliveA[aliveIndex] : gAliveB[aliveIndex];
}

uint GetAliveCount(uint listIndex) {
	return gCounters.Load(listIndex == 0u ? kAliveACountOffset : kAliveBCountOffset);
}

bool IsVisibleInFrustum(float3 position, float radius) {
	if (Counts.w == 0u) {
		return true;
	}
	float4 viewPosition = mul(ViewMatrix, float4(position, 1.0f));
	float4 clipPosition = mul(ProjectionMatrix, viewPosition);
	if (clipPosition.w <= 0.001f) {
		return false;
	}
	float clipPadding = max(0.02f * clipPosition.w, radius * ViewportParams.z);
	return abs(clipPosition.x) <= clipPosition.w + clipPadding &&
		abs(clipPosition.y) <= clipPosition.w + clipPadding &&
		clipPosition.z >= -clipPadding &&
		clipPosition.z <= clipPosition.w + clipPadding;
}

void InitializeOrClear(uint threadIndex) {
	uint capacity = Counts.x;
	if (InitializePool != 0u && threadIndex < capacity) {
		gDeadList[threadIndex] = capacity - 1u - threadIndex;
	}
	if (threadIndex != 0u) {
		return;
	}
	if (InitializePool != 0u) {
		gCounters.Store(kDeadCountOffset, capacity);
		gCounters.Store(kAliveACountOffset, 0u);
		gCounters.Store(kAliveBCountOffset, 0u);
		gCounters.Store(kInitializedOffset, 1u);
	}
	else {
		gCounters.Store(WriteAliveIndex == 0u ? kAliveACountOffset : kAliveBCountOffset, 0u);
	}
	gCounters.Store(kSpawnDroppedOffset, 0u);
	gCounters.Store(kVisibleDroppedOffset, 0u);
	uint bucketCapacity = max(1u, capacity / kAlphaBucketCount);
	[unroll]
	for (uint group = 0u; group < kDrawGroupCount; ++group) {
		uint vertexCount = (group == 1u || group >= 10u) ? 36u : 6u;
		uint startInstance = 0u;
		if (group == 1u) {
			startInstance = capacity;
		}
		else if (group >= 2u && group < 10u) {
			startInstance = capacity * 2u + (group - 2u) * bucketCapacity;
		}
		else if (group >= 10u) {
			startInstance = capacity * 3u + (group - 10u) * bucketCapacity;
		}
		uint recordOffset = group * 16u;
		gIndirectArgs.Store(recordOffset + 0u, vertexCount);
		gIndirectArgs.Store(recordOffset + 4u, 0u);
		gIndirectArgs.Store(recordOffset + 8u, 0u);
		gIndirectArgs.Store(recordOffset + 12u, startInstance);
	}
}

void SpawnParticle(uint spawnIndex) {
	if (spawnIndex >= SpawnInfo.x) {
		return;
	}
	GpuEffectSpawnCommand command = (GpuEffectSpawnCommand)0;
	bool commandFound = false;
	// Commands are uploaded in cumulative spawn order. Binary search avoids the
	// O(particles * commands) upload-buffer traffic that used to amplify burst
	// frames containing many exact-state or graph-emitter spawn commands.
	uint searchBegin = 0u;
	uint searchEnd = Counts.y;
	[loop]
	while (searchBegin < searchEnd) {
		uint commandIndex = searchBegin + (searchEnd - searchBegin) / 2u;
		GpuEffectSpawnCommand candidate = gSpawnCommands[commandIndex];
		uint firstParticle = candidate.dispatchParams.x;
		uint particleEnd = firstParticle + candidate.dispatchParams.y;
		if (spawnIndex < firstParticle) {
			searchEnd = commandIndex;
		}
		else if (spawnIndex >= particleEnd) {
			searchBegin = commandIndex + 1u;
		}
		else {
			command = candidate;
			commandFound = true;
			break;
		}
	}
	if (!commandFound) {
		return;
	}
	uint slotIndex = 0u;
	if (!TryConsumeDeadSlot(slotIndex)) {
		uint ignored = 0u;
		gCounters.InterlockedAdd(kSpawnDroppedOffset, 1u, ignored);
		return;
	}
	GpuEffectParticle particle = command.particle;
	uint localIndex = spawnIndex - command.dispatchParams.x;
	uint randomSeed = command.dispatchParams.z ^ (localIndex + 1u) * 747796405u;
	if ((command.dispatchParams.w & (1u << 2u)) == 0u) {
		float3 jitterRandom = float3(
			Hash01(randomSeed ^ 0x68bc21ebu) * 2.0f - 1.0f,
			Hash01(randomSeed ^ 0x02e5be93u) * 2.0f - 1.0f,
			Hash01(randomSeed ^ 0x967a889bu) * 2.0f - 1.0f);
		float3 localPosition = command.localOffset.xyz + jitterRandom * command.localJitter.xyz;
		if ((command.dispatchParams.w & (1u << 1u)) != 0u && command.velocityCoverage.w > 0.0f) {
			float coverageAngle = Hash01(randomSeed ^ 0xb5297a4du) * 6.28318531f;
			float diskRadius = sqrt(Hash01(randomSeed ^ 0x1b56c4e9u));
			float coverageRatio = lerp(command.coverageParams.x, command.coverageParams.y, diskRadius);
			float radialDistance = command.velocityCoverage.w * coverageRatio;
			localPosition.x = command.localOffset.x + cos(coverageAngle) * radialDistance;
			localPosition.z = command.localOffset.z + sin(coverageAngle) * radialDistance;
		}
		particle.positionAge.xyz = command.origin.xyz +
			command.tangent.xyz * localPosition.x +
			command.normal.xyz * localPosition.y +
			command.forward.xyz * localPosition.z;
		particle.positionAge.w = 0.0f;
		float3 direction = RandomDirectionInCone(randomSeed, particle.velocityLifetime.xyz, command.velocityCoverage.z);
		float speed = lerp(command.velocityCoverage.x, command.velocityCoverage.y, Hash01(randomSeed ^ 0xc2b2ae35u));
		particle.velocityLifetime.xyz = direction * speed;
		[branch] if ((particle.topology1.w & (1u<<6u)) != 0u) {
			uint program=(uint)particle.ribbonEndReserved.w;
			float4 endpoints=gSourceSpritePrograms[program], meta=gSourceSpritePrograms[program+2u];
			float x=Hash01(randomSeed^0x165667b1u);
			float2 q=float2(x,meta.z>0.5f?x:Hash01(randomSeed^0x5d85a4bdu));
			float2 birth=lerp(endpoints.xy,endpoints.zw,q)*command.origin.w;
			particle.axisRight.w=birth.x; particle.axisUp.w=birth.y;
			particle.velocityLifetime.w=max(0.001f,lerp(meta.x,meta.y,Hash01(randomSeed^0x27d4eb2fu)));
		} else {
			float lifetimeScale = lerp(0.86f, 1.14f, Hash01(randomSeed ^ 0x27d4eb2fu));
			float sizeScale = lerp(0.88f, 1.12f, Hash01(randomSeed ^ 0x165667b1u));
			particle.velocityLifetime.w = max(0.01f, particle.velocityLifetime.w * lifetimeScale);
			particle.sizeParams.xyz *= sizeScale;
		}
		particle.physicsParams.w += (Hash01(randomSeed ^ 0xd3a2646cu) * 2.0f - 1.0f) * 0.45f;
		if ((particle.topology1.z & 0xffu) == 7u) {
			particle.physicsParams.w += Hash01(randomSeed ^ 0xa511e9b3u) * 6.28318531f;
			particle.geometryParams.x *= Hash01(randomSeed ^ 0x63d83595u) < 0.5f ? -1.0f : 1.0f;
		}
		particle.identity.x = randomSeed;
		particle.moduleOriginPhase.w += Hash01(randomSeed ^ 0xfd7046c5u) * 0.35f;
	}
	gParticlePool[slotIndex] = particle;
	AppendAlive(ReadAliveIndex, slotIndex);
}

void ApplyModules(inout GpuEffectParticle particle, float normalizedAge, float dt) {
	uint moduleFlags = particle.topology1.y;
	float3 position = particle.positionAge.xyz;
	float3 velocity = particle.velocityLifetime.xyz;
	if ((moduleFlags & 1u) != 0u && particle.moduleParams0.x > 0.0f) {
		float frequency = max(0.05f, particle.moduleParams0.y);
		float seed = (float)(particle.identity.x & 0xffffu);
		float px = position.x * frequency + particle.positionAge.w * 0.85f;
		float py = position.y * frequency + particle.positionAge.w * 0.47f;
		float pz = position.z * frequency - particle.positionAge.w * 0.63f;
		float3 field = float3(
			WaveNoise(py, pz, px, seed + 13.0f),
			WaveNoise(pz, px, py, seed + 29.0f) * 0.65f,
			WaveNoise(px, py, pz, seed + 47.0f));
		velocity += field * (particle.moduleParams0.x * sin(normalizedAge * 3.14159265f) * dt);
	}
	if ((moduleFlags & 2u) != 0u && abs(particle.moduleParams0.z) > 0.0001f) {
		float3 radial = position - particle.moduleOriginPhase.xyz;
		float3 radialXZ = float3(radial.x, 0.0f, radial.z);
		float radius = max(0.05f, particle.moduleParams0.w);
		float distanceToAxis = length(radialXZ);
		float falloff = 1.0f - min(distanceToAxis / radius, 1.0f);
		float3 tangent = SafeNormalize(float3(-radialXZ.z, 0.0f, radialXZ.x), float3(1.0f, 0.0f, 0.0f));
		velocity += (tangent + float3(0.0f, 0.35f * falloff, 0.0f)) * particle.moduleParams0.z * falloff * dt;
	}
	if ((moduleFlags & 8u) != 0u && abs(particle.moduleParams1.x) > 0.0001f) {
		float3 radial = position - particle.moduleOriginPhase.xyz;
		float3 tangent = SafeNormalize(cross(float3(0.0f, 1.0f, 0.0f), radial), float3(1.0f, 0.0f, 0.0f));
		float fade = 0.35f + 0.65f * (1.0f - normalizedAge);
		velocity += tangent * particle.moduleParams1.x * fade * dt;
	}
	if ((moduleFlags & 4u) != 0u) {
		float dynamicScale = max(0.05f, particle.moduleParams1.y);
		particle.atlasMaterial1.z |= 1u;
		particle.uvEndCurrent.z += dt * 0.18f * dynamicScale;
		particle.uvEndCurrent.w -= dt * 0.13f * dynamicScale;
		particle.materialParams.y = max(particle.materialParams.y, (0.12f + normalizedAge * 0.28f) * min(dynamicScale, 2.0f));
		particle.materialParams.z = max(particle.materialParams.z, (0.10f + sin(normalizedAge * 3.14159265f) * 0.22f) * min(dynamicScale, 2.0f));
	}
	float speed = length(velocity);
	if (speed > 18.0f) {
		velocity *= 18.0f / speed;
	}
	particle.velocityLifetime.xyz = velocity;
}

// The alpha table is drawn in increasing bucket order. These mode IDs are the
// VfxSortMode ABI, not a shader-local ordering. This is coarse ordering within
// each material/geometry pass, not an exact sort of every translucent fragment.
uint ParticleAlphaBucket(uint sortMode, float normalizedAge, float viewDepth, uint particleIndex) {
	uint result = particleIndex % kAlphaBucketCount;
	if (sortMode != 0u) {
		float key = sortMode == 1u ? viewDepth / 160.0f : normalizedAge;
		key = key < 0.0f ? 0.0f : (key > 1.0f ? 1.0f : key);
		uint bin = (uint)(key * kAlphaBucketCount);
		if (bin >= kAlphaBucketCount) bin = kAlphaBucketCount - 1u;
		result = sortMode == 2u ? bin : kAlphaBucketCount - 1u - bin;
	}
	return result;
}

bool BuildInstance(GpuEffectParticle particle, uint particleIndex, out EffectInstance instance, out uint drawGroup, out uint groupCapacity) {
	instance = (EffectInstance)0;
	uint packedTypes = particle.topology1.z;
	uint shape = packedTypes & 0xffu;
	uint blendMode = (packedTypes >> 8u) & 1u;
	uint facingMode = (packedTypes >> 9u) & 1u;
	uint sortMode = (packedTypes >> 10u) & 3u;
	uint behaviorFlags = particle.topology1.w;
	float lifetime = max(0.001f, particle.velocityLifetime.w);
	float normalizedAge = saturate(particle.positionAge.w / lifetime);
	float size = (behaviorFlags & (1u << 1u)) != 0u
		? EvaluateThreePointFloat(particle.sizeParams.x, particle.sizeParams.y, particle.sizeParams.z, particle.sizeParams.w, normalizedAge)
		: lerp(particle.sizeParams.x, particle.sizeParams.z, normalizedAge);
	float pulseWave = 0.5f + 0.5f * sin(normalizedAge * 19.0f + particle.moduleOriginPhase.w);
	size *= 1.0f + max(0.0f, particle.moduleParams1.w) * 0.18f * pulseWave;
	float aspect = max(0.05f, particle.geometryParams.y);
	[branch] if ((behaviorFlags & (1u<<6u)) != 0u) {
		uint program=(uint)particle.ribbonEndReserved.w;
		float4 range=gSourceSpritePrograms[program+1u];
		// Source module seeds by particle identity, not simulation/frame age.
		uint salt=particle.identity.x^0x7feb352du;
		float2 factor=lerp(range.xy,range.zw,float2(Hash01(salt),Hash01(salt^0x27d4eb2fu)));
		float2 fullSize=abs(float2(particle.axisRight.w,particle.axisUp.w)*factor*
			SourceSpriteAgeScale(program,(uint)gSourceSpritePrograms[program+2u].w,normalizedAge));
		// This procedural quad is [-1,+1], whereas imported SpriteSize is full extent.
		size=fullSize.y*0.5f; aspect=fullSize.x/max(1e-10f,fullSize.y);
	}
	float linearFade = 1.0f - normalizedAge;
	float fade = shape == 1u ? linearFade : linearFade * linearFade;
	if (size <= 0.0001f || fade <= 0.001f) {
		drawGroup = 0u;
		groupCapacity = 0u;
		return false;
	}
	float conservativeRadius = size * max(1.0f, abs(aspect)) * (shape == 7u ? max(1.0f, particle.materialParams.w) : 1.0f) * 1.65f + 0.35f;
	if (!IsVisibleInFrustum(particle.positionAge.xyz, conservativeRadius)) {
		drawGroup = 0u;
		groupCapacity = 0u;
		return false;
	}

	float3 toParticle = particle.positionAge.xyz - CameraPosition.xyz;
	float cameraDistance = length(toParticle);
	float viewDepth = max(0.5f, abs(dot(toParticle, CameraForward.xyz)));
	float radiusPixels = size * max(1.0f, abs(aspect)) * ViewportParams.y * ViewportParams.z / viewDepth;
	if (SpawnInfo.y == 0u && blendMode == 1u && (shape == 0u || shape == 2u || shape == 5u)) {
		// Priority 2 represents hit/impact readability. Never stochastic-thin it:
		// those are the exact sparks, dust and fire layers the player uses to read
		// attack force and range. Only ambient/continuous alpha fill participates
		// in screen-space overdraw budgeting.
		if (particle.identity.y < 2u) {
			float keepRatio = min(1.0f, TuningParams.w / max(1.0f, radiusPixels));
			if (cameraDistance > TuningParams.z) {
				keepRatio *= saturate(TuningParams.z / max(TuningParams.z, cameraDistance));
			}
			float minimumKeep = particle.identity.y == 1u ? 0.65f : 0.35f;
			keepRatio = max(minimumKeep, keepRatio);
			if (Hash01(particle.identity.x ^ particle.identity.w ^ particle.topology0.z * 374761393u) > keepRatio) {
				drawGroup = 0u;
				groupCapacity = 0u;
				return false;
			}
		}
	}

	float4 color = (behaviorFlags & (1u << 0u)) != 0u
		? EvaluateThreePointColor(particle.colorStart, particle.colorMid, particle.colorEnd, particle.curveTimes.x, normalizedAge)
		: particle.colorBase;
	float emissive = (behaviorFlags & (1u << 2u)) != 0u
		? max(0.0f, EvaluateThreePointFloat(particle.emissiveCurve.x, particle.emissiveCurve.y, particle.emissiveCurve.z, particle.curveTimes.y, normalizedAge))
		: particle.physicsParams.z;
	float dissolve = (behaviorFlags & (1u << 3u)) != 0u
		? saturate(EvaluateThreePointFloat(particle.dissolveCurve.x, particle.dissolveCurve.y, particle.dissolveCurve.z, particle.curveTimes.z, normalizedAge))
		: particle.materialParams.y;
	float distortion = (behaviorFlags & (1u << 4u)) != 0u
		? saturate(EvaluateThreePointFloat(particle.distortionCurve.x, particle.distortionCurve.y, particle.distortionCurve.z, particle.moduleParams2.z, normalizedAge))
		: particle.materialParams.z;
	float2 uvScroll = (behaviorFlags & (1u << 5u)) != 0u
		? EvaluateThreePointVector2(particle.uvStartMid.xy, particle.uvStartMid.zw, particle.uvEndCurrent.xy, particle.moduleParams2.w, normalizedAge)
		: particle.uvEndCurrent.zw;
	float colorScale = blendMode == 0u ? emissive * TuningParams.x : TuningParams.y;
	color.rgb *= colorScale;
	color.a = min(1.0f, color.a * fade * (blendMode == 1u ? TuningParams.y : 1.0f));

	uint atlasFrameCount = max(1u, particle.atlasMaterial0.y);
	float frameProgress = particle.moduleParams1.z > 0.0f
		? particle.moduleParams2.x + particle.positionAge.w * particle.moduleParams1.z
		: particle.moduleParams2.x + min(normalizedAge, 0.999f) * (float)atlasFrameCount;
	frameProgress = max(0.0f, frameProgress);
	float frameFloor = floor(frameProgress);
	uint frame = ((uint)frameFloor) % atlasFrameCount;
	uint nextFrame = (frame + 1u) % atlasFrameCount;
	uint atlasIndex = particle.atlasMaterial0.x + frame;
	uint atlasNextIndex = particle.atlasMaterial0.x + nextFrame;

	instance.origin = particle.positionAge.xyz;
	instance.color = color;
	instance.colorEnd = color;
	instance.params = float4((float)shape, particle.geometryParams.z, (float)blendMode, (float)atlasIndex);
	instance.params2 = float4(particle.geometryParams.w, (float)particle.atlasMaterial0.z, (float)particle.atlasMaterial1.w, (float)particle.topology0.x);
	instance.params3 = float4((float)particle.atlasMaterial0.w, (float)particle.atlasMaterial1.y, (float)particle.atlasMaterial1.x, (float)particle.atlasMaterial1.z);
	instance.params4 = float4(normalizedAge, particle.materialParams.x, distortion, dissolve);
	instance.params5 = float4(uvScroll, particle.moduleOriginPhase.w, particle.moduleParams1.w);
	instance.params6 = float4((float)atlasNextIndex, saturate(frameProgress - frameFloor), particle.topology1.x == 6u ? 1.0f : 0.0f, 0.0f);

	if (shape == 6u) {
		if (particle.topology0.z + 1u >= particle.topology0.w) {
			drawGroup = 0u;
			groupCapacity = 0u;
			return false;
		}
		float3 segmentDirection = SafeNormalize(particle.ribbonEndReserved.xyz - particle.positionAge.xyz, CameraForward.xyz);
		float3 cameraWidth = SafeNormalize(cross(segmentDirection, CameraForward.xyz), particle.axisUp.xyz);
		float worldWeight = facingMode != 0u ? 0.88f : 0.62f;
		float3 widthAxis = SafeNormalize(lerp(cameraWidth, particle.axisUp.xyz, worldWeight), CameraRight.xyz);
		float segmentCount = max(1.0f, (float)(particle.topology0.w - 1u));
		float uvScale = max(0.05f, particle.moduleParams2.y);
		instance.axisRight = widthAxis;
		instance.axisUp = float3(
			(float)particle.topology0.z / segmentCount,
			(float)(particle.topology0.z + 1u) / segmentCount,
			0.0f);
		instance.axisForward = particle.ribbonEndReserved.xyz;
		instance.drawParams = float4(1.0f, size, size, uvScale);
	}
	else if (shape == 7u) {
		float meshSize = size * max(0.65f, aspect * 0.55f);
		float yaw = particle.physicsParams.w;
		float c = cos(yaw);
		float s = sin(yaw);
		float3 baseRight = SafeNormalize(particle.axisRight.xyz, CameraRight.xyz);
		float3 baseUp = SafeNormalize(particle.axisUp.xyz, CameraUp.xyz);
		float3 baseForward = SafeNormalize(cross(baseRight, baseUp), CameraForward.xyz);
		float3 meshRight = SafeNormalize(baseRight * c + baseForward * s, baseRight);
		float3 meshForward = SafeNormalize(baseRight * -s + baseForward * c, baseForward);
		uint meshKind = particle.topology1.x;
		float kindStretch = meshKind == 2u ? 1.65f : (meshKind == 3u ? 1.35f : 1.0f);
		float sx = meshSize * particle.materialParams.w * (meshKind == 5u ? 1.35f : 0.82f);
		float sy = meshSize * particle.materialParams.w * (meshKind == 6u ? 0.64f : kindStretch);
		float sz = meshSize * particle.materialParams.w * (meshKind == 4u ? 0.56f : 0.78f);
		instance.axisRight = meshRight * sx;
		instance.axisUp = baseUp * sy;
		instance.axisForward = meshForward * sz;
		instance.drawParams = float4(2.0f, (float)meshKind, 0.0f, 0.0f);
	}
	else if (shape == 1u) {
		float3 fallbackDirection = facingMode != 0u ? SafeNormalize(particle.axisRight.xyz, CameraRight.xyz) : CameraRight.xyz;
		float3 sparkDirection = SafeNormalize(particle.velocityLifetime.xyz, fallbackDirection);
		float3 fallbackWidth = SafeNormalize(cross(sparkDirection, float3(0.0f, 1.0f, 0.0f)), CameraRight.xyz);
		float3 widthAxis = SafeNormalize(cross(sparkDirection, CameraForward.xyz), fallbackWidth);
		instance.axisRight = sparkDirection * size * max(1.0f, aspect);
		instance.axisUp = widthAxis * max(size * 0.12f, 0.0025f);
		instance.axisForward = CameraForward.xyz;
		instance.drawParams = float4(0.0f, 0.0f, 0.0f, 0.0f);
	}
	else {
		float c = cos(particle.physicsParams.w);
		float s = sin(particle.physicsParams.w);
		float3 baseRight = facingMode != 0u ? SafeNormalize(particle.axisRight.xyz, CameraRight.xyz) : CameraRight.xyz;
		float3 baseUp = facingMode != 0u ? SafeNormalize(particle.axisUp.xyz, CameraUp.xyz) : CameraUp.xyz;
		instance.axisRight = (baseRight * c + baseUp * s) * size * aspect;
		instance.axisUp = (baseRight * -s + baseUp * c) * size;
		instance.axisForward = CameraForward.xyz;
		instance.drawParams = float4(0.0f, 0.0f, 0.0f, 0.0f);
	}

	uint meshOffset = shape == 7u ? 1u : 0u;
	if (blendMode == 0u) {
		drawGroup = meshOffset;
		groupCapacity = Counts.x;
	}
	else {
		uint orderedBucket = ParticleAlphaBucket(sortMode, normalizedAge, viewDepth, particleIndex);
		drawGroup = (meshOffset == 0u ? 2u : 10u) + orderedBucket;
		groupCapacity = max(1u, Counts.x / kAlphaBucketCount);
	}
	return true;
}

void UpdateParticle(uint aliveIndex) {
	uint aliveCount = GetAliveCount(ReadAliveIndex);
	if (aliveIndex >= aliveCount || aliveIndex >= Counts.x) {
		return;
	}
	uint particleIndex = GetAliveParticleIndex(ReadAliveIndex, aliveIndex);
	if (particleIndex >= Counts.x) {
		return;
	}
	GpuEffectParticle particle = gParticlePool[particleIndex];
	float dt = min(max(ViewportParams.w, 0.0f), 0.10f);
	particle.positionAge.w += dt;
	if (particle.positionAge.w >= particle.velocityLifetime.w) {
		uint deadWriteIndex = 0u;
		gCounters.InterlockedAdd(kDeadCountOffset, 1u, deadWriteIndex);
		if (deadWriteIndex < Counts.x) {
			gDeadList[deadWriteIndex] = particleIndex;
		}
		return;
	}
	float normalizedAge = saturate(particle.positionAge.w / max(0.001f, particle.velocityLifetime.w));
	ApplyModules(particle, normalizedAge, dt);
	float damping = exp(-max(0.0f, particle.physicsParams.y) * dt);
	particle.velocityLifetime.xz *= damping;
	particle.velocityLifetime.y = particle.velocityLifetime.y * damping + particle.physicsParams.x * dt;
	float3 displacement = particle.velocityLifetime.xyz * dt;
	particle.positionAge.xyz += displacement;
	particle.ribbonEndReserved.xyz += displacement;
	particle.physicsParams.w += particle.geometryParams.x * dt;
	gParticlePool[particleIndex] = particle;
	AppendAlive(WriteAliveIndex, particleIndex);

	EffectInstance instance;
	uint drawGroup = 0u;
	uint groupCapacity = 0u;
	if (!BuildInstance(particle, particleIndex, instance, drawGroup, groupCapacity)) {
		return;
	}
	uint localIndex = 0u;
	uint instanceCountOffset = drawGroup * 16u + 4u;
	if (!TryReserveRawCounter(instanceCountOffset, groupCapacity, localIndex)) {
		uint ignored = 0u;
		gCounters.InterlockedAdd(kVisibleDroppedOffset, 1u, ignored);
		return;
	}
	uint bucketCapacity = max(1u, Counts.x / kAlphaBucketCount);
	uint outputIndex = 0u;
	if (drawGroup == 0u) {
		outputIndex = localIndex;
	}
	else if (drawGroup == 1u) {
		outputIndex = Counts.x + localIndex;
	}
	else if (drawGroup < 10u) {
		outputIndex = Counts.x * 2u + (drawGroup - 2u) * bucketCapacity + localIndex;
	}
	else {
		outputIndex = Counts.x * 3u + (drawGroup - 10u) * bucketCapacity + localIndex;
	}
	gOutputInstances[outputIndex] = instance;
}

[numthreads(128, 1, 1)]
void main(uint3 dispatchThreadId : SV_DispatchThreadID) {
	if (PassKind == 0u) {
		InitializeOrClear(dispatchThreadId.x);
	}
	else if (PassKind == 1u) {
		SpawnParticle(dispatchThreadId.x);
	}
	else {
		UpdateParticle(dispatchThreadId.x);
	}
}
