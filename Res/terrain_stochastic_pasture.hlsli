// Triangular world-space blend of decorrelated views of one authored material.
// Colour, NormalDX and packed ORM always share a view and texture footprint.
struct TerrainPastureSample {
	float3 color;
	float3 encodedNormal;
	float4 orm;
};

// Apply only to the authored exposed-stone layer. Keep the near NormalDX
// relief, and use one shared coarser footprint on the mixed distant flanks.
TerrainPastureSample SampleTerrainExposedRock(float2 uv, float2 worldXZ, float stoneWeight) {
	const float distanceFromEye = length(worldXZ - CameraPosition.xz);
	const float amount = smoothstep(22.0f, 66.0f, distanceFromEye) * smoothstep(0.06f, 0.26f, stoneWeight);
	const float scale = exp2(3.5f * amount);
	const float2 dx = ddx(uv) * scale, dy = ddy(uv) * scale;
	TerrainPastureSample result;
	result.color = TerrainLayerTexture2.SampleGrad(TerrainSampler, uv, dx, dy).rgb;
	result.encodedNormal = TerrainLayerNormal2.SampleGrad(TerrainSampler, uv, dx, dy).rgb;
	result.orm = TerrainLayerOrm2.SampleGrad(TerrainSampler, uv, dx, dy);
	return result;
}

float2 TerrainPastureQuarterTurn(float2 p, uint turn) {
	float2 result = (turn & 1u) ? float2(-p.y, p.x) : p;
	return (turn & 2u) ? -result : result;
}

TerrainPastureSample ReadTerrainPasture(float2 uv, float2 dx, float2 dy) {
	TerrainPastureSample sample;
	sample.color = TerrainLayerTexture0.SampleGrad(TerrainSampler, uv, dx, dy).rgb;
	sample.encodedNormal = TerrainLayerNormal0.SampleGrad(TerrainSampler, uv, dx, dy).rgb;
	sample.orm = TerrainLayerOrm0.SampleGrad(TerrainSampler, uv, dx, dy);
	return sample;
}

TerrainPastureSample ReadTerrainPastureView(float2 vertex, float2 flatUV, float2 dx, float2 dy, float2 aspect) {
	const uint turn = (uint)(4.0f * TerrainHash21(vertex + float2(43.7f, 19.6f)));
	const float2 offset = float2(TerrainHash21(vertex + float2(13.4f, 81.7f)),
		TerrainHash21(vertex + float2(92.1f, 37.5f)));
	TerrainPastureSample sample = ReadTerrainPasture(TerrainPastureQuarterTurn(flatUV, turn) * aspect + offset,
		TerrainPastureQuarterTurn(dx, turn) * aspect, TerrainPastureQuarterTurn(dy, turn) * aspect);
	// Our NormalDX tangent Y faces -V. Mirroring into/out of UV space makes
	// the inverse UV quarter turn a forward turn in this tangent contract.
	sample.encodedNormal.xy = 0.5f + TerrainPastureQuarterTurn(sample.encodedNormal.xy - 0.5f, turn);
	return sample;
}

TerrainPastureSample BlendTerrainPastureViews(float2 localMetres, float2 flatUV, float2 dx, float2 dy) {
	const float2 p = localMetres / 7.0f;
	const float2 skew = float2(p.x - p.y * 0.577350269f, p.y * 1.154700538f);
	const float2 cell = floor(skew), f = frac(skew);
	const bool lower = f.x + f.y <= 1.0f;
	const float2 aVertex = cell + (lower ? float2(0.0f, 0.0f) : float2(1.0f, 1.0f));
	float3 w = lower ? float3(1.0f - f.x - f.y, f.x, f.y) : float3(f.x + f.y - 1.0f, 1.0f - f.y, 1.0f - f.x);
	w = saturate(w);
	w *= w; // continuous across the common edge; favour the nearest source
	w /= (w.x + w.y + w.z);
	const float2 aspect = float2(1.0f, LayerHeightStrengths.x);
	const TerrainPastureSample a = ReadTerrainPastureView(aVertex, flatUV, dx, dy, aspect);
	const TerrainPastureSample b = ReadTerrainPastureView(cell + float2(1.0f, 0.0f), flatUV, dx, dy, aspect);
	const TerrainPastureSample c = ReadTerrainPastureView(cell + float2(0.0f, 1.0f), flatUV, dx, dy, aspect);
	TerrainPastureSample result;
	result.color = a.color*w.x + b.color*w.y + c.color*w.z;
	result.encodedNormal = a.encodedNormal*w.x + b.encodedNormal*w.y + c.encodedNormal*w.z;
	result.orm = a.orm*w.x + b.orm*w.y + c.orm*w.z;
	return result;
}

TerrainPastureSample SampleTerrainPasture(float2 localMetres, float2 oldUV, float2 worldXZ, float grassWeight) {
	const float distanceFromEye = length(worldXZ - CameraPosition.xz);
	const float fade = smoothstep(32.0f, 64.0f, distanceFromEye) * smoothstep(0.40f, 0.74f, grassWeight);
	const float2 oldDx = ddx(oldUV), oldDy = ddy(oldUV);
	const float2 flatUV = TerrainFlatUvXZ(float3(localMetres.x, 0.0f, localMetres.y), LayerMaterial0.z);
	// Freeze the footprint before cell hashing and branching. Finite differences
	// across two different tile offsets are not texture derivatives.
	const float2 dx = ddx(flatUV), dy = ddy(flatUV);
	TerrainPastureSample result;
	[branch] if (fade > 0.0f) {
		// Filter photo-scale detail at grazing distance. The shared gradients
		// remain coherent across channels without changing the macro ground.
		const float footprintScale = exp2(3.0f * smoothstep(46.0f, 102.0f, distanceFromEye));
		result = BlendTerrainPastureViews(localMetres, flatUV, dx * footprintScale, dy * footprintScale);
		[branch] if (fade < 1.0f) {
			const TerrainPastureSample previous = ReadTerrainPasture(oldUV, oldDx, oldDy);
			result.color = lerp(previous.color, result.color, fade);
			result.encodedNormal = lerp(previous.encodedNormal, result.encodedNormal, fade);
			result.orm = lerp(previous.orm, result.orm, fade);
		}
	} else {
		result = ReadTerrainPasture(oldUV, oldDx, oldDy);
	}
	return result;
}
