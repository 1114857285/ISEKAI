/*
GPU battlefield broad phase. Soldiers are inserted into a fixed-capacity
hashed uniform grid, then each soldier expands through nearby cells until the
nearest hostile is guaranteed. This replaces the previous all-pairs global
buffer scan and leaves the grid resident for later projectile/body passes.
*/

struct SoldierGpuState
{
	float3 position;
	uint soldierId;

	float3 forward;
	uint armyId;

	float3 velocity;
	uint squadId;

	uint unitType;
	uint lod;
	uint alive;
	uint currentTargetId;

	float hp;
	float collisionRadius;
	float2 padding;
};

struct BattleComputeOutput
{
	uint soldierId;
	uint alive;
	float3 debugVector;
	float hp;
	uint nearestHostileId;
	uint nearestHostileAlive;
	float nearestHostileDistanceSq;
	uint candidateCount;
};

cbuffer BattleComputeParams : register(b0)
{
	uint soldierCount;
	uint frameIndex;
	float deltaTime;
	uint debugMode;
};

cbuffer BattleComputePassParams : register(b1)
{
	uint passKind; // 0: clear grid, 1: build grid, 2: query hostiles
	uint gridBucketCount;
	uint gridBucketCapacity;
	uint passPadding;
};

StructuredBuffer<SoldierGpuState> gSoldiers : register(t0);
RWStructuredBuffer<BattleComputeOutput> gOutput : register(u0);
RWStructuredBuffer<uint> gGridCounts : register(u1);
RWStructuredBuffer<uint> gGridEntries : register(u2);

static const float kGridCellSize = 4.0f;
static const int kGridMaxSearchRing = 32;

int2 SoldierCell(float3 position)
{
	return int2(floor(position.xz / kGridCellSize));
}

uint HashGridCell(int2 cell)
{
	uint x = asuint(cell.x);
	uint z = asuint(cell.y);
	uint hash = (x * 0x8da6b343u) ^ (z * 0xd8163841u);
	hash ^= hash >> 16u;
	return hash & (gridBucketCount - 1u);
}

void ClearGrid(uint index)
{
	if (index < gridBucketCount)
	{
		gGridCounts[index] = 0u;
	}
}

void InsertSoldier(uint index)
{
	if (index >= soldierCount)
	{
		return;
	}
	SoldierGpuState soldier = gSoldiers[index];
	if (soldier.alive == 0u)
	{
		return;
	}
	uint bucket = HashGridCell(SoldierCell(soldier.position));
	uint entryOffset = 0u;
	InterlockedAdd(gGridCounts[bucket], 1u, entryOffset);
	if (entryOffset < gridBucketCapacity)
	{
		gGridEntries[bucket * gridBucketCapacity + entryOffset] = index;
	}
}

void QueryNearestHostile(uint index)
{
	if (index >= soldierCount)
	{
		return;
	}

	SoldierGpuState soldier = gSoldiers[index];
	BattleComputeOutput output = (BattleComputeOutput)0;
	output.soldierId = soldier.soldierId;
	output.alive = soldier.alive;
	output.debugVector = soldier.forward;
	output.hp = soldier.hp;

	if (soldier.alive != 0u)
	{
		int2 originCell = SoldierCell(soldier.position);
		float bestDistanceSq = 3.402823466e+38f;
		bool nearestGuaranteed = false;
		bool bucketOverflowed = false;
		[loop]
		for (int ring = 0; ring <= kGridMaxSearchRing; ++ring)
		{
			[loop]
			for (int cellZ = -ring; cellZ <= ring; ++cellZ)
			{
				[loop]
				for (int cellX = -ring; cellX <= ring; ++cellX)
				{
					if (ring > 0 && abs(cellX) != ring && abs(cellZ) != ring)
					{
						continue;
					}
					int2 queryCell = originCell + int2(cellX, cellZ);
					uint bucket = HashGridCell(queryCell);
					uint rawEntryCount = gGridCounts[bucket];
					bucketOverflowed = bucketOverflowed || rawEntryCount > gridBucketCapacity;
					uint entryCount = min(rawEntryCount, gridBucketCapacity);
					[loop]
					for (uint entry = 0u; entry < entryCount; ++entry)
					{
						uint candidateIndex = gGridEntries[bucket * gridBucketCapacity + entry];
						if (candidateIndex == index || candidateIndex >= soldierCount)
						{
							continue;
						}
						SoldierGpuState candidate = gSoldiers[candidateIndex];
						// Hash collisions share buckets. Exact cell filtering keeps the
						// broad phase conservative without returning duplicate far cells.
						if (any(SoldierCell(candidate.position) != queryCell) ||
							candidate.alive == 0u || candidate.armyId == soldier.armyId)
						{
							continue;
						}
						float3 delta = candidate.position - soldier.position;
						delta.y = 0.0f;
						float distanceSq = dot(delta, delta);
						output.candidateCount += 1u;
						if (distanceSq < bestDistanceSq)
						{
							bestDistanceSq = distanceSq;
							output.nearestHostileId = candidate.soldierId;
							output.nearestHostileAlive = candidate.alive;
							output.nearestHostileDistanceSq = distanceSq;
						}
					}
				}
			}
			// Every unvisited cell is now at least approximately (ring - 1)
			// cells away. Once the current best is inside that conservative
			// radius, expanding farther cannot improve it.
			float guaranteedRadius = max(0.0f, (float)(ring - 1) * kGridCellSize);
			if (output.nearestHostileId != 0u && bestDistanceSq <= guaranteedRadius * guaranteedRadius)
			{
				nearestGuaranteed = true;
				break;
			}
		}
		if (bucketOverflowed || !nearestGuaranteed)
		{
			// Fixed buckets keep the common path bounded. A crowded/hash-collided
			// bucket or an unusually separated army must not change gameplay, so
			// only that soldier falls back to the exact all-pairs query on GPU.
			bestDistanceSq = 3.402823466e+38f;
			output.nearestHostileId = 0u;
			output.nearestHostileAlive = 0u;
			output.nearestHostileDistanceSq = 0.0f;
			output.candidateCount = 0u;
			[loop]
			for (uint candidateIndex = 0u; candidateIndex < soldierCount; ++candidateIndex)
			{
				if (candidateIndex == index)
				{
					continue;
				}
				SoldierGpuState candidate = gSoldiers[candidateIndex];
				if (candidate.alive == 0u || candidate.armyId == soldier.armyId)
				{
					continue;
				}
				float3 delta = candidate.position - soldier.position;
				delta.y = 0.0f;
				float distanceSq = dot(delta, delta);
				output.candidateCount += 1u;
				if (distanceSq < bestDistanceSq)
				{
					bestDistanceSq = distanceSq;
					output.nearestHostileId = candidate.soldierId;
					output.nearestHostileAlive = candidate.alive;
					output.nearestHostileDistanceSq = distanceSq;
				}
			}
		}
	}

	gOutput[index] = output;
}

[numthreads(128, 1, 1)]
void main(uint3 dispatchThreadId : SV_DispatchThreadID)
{
	uint i = dispatchThreadId.x;
	if (passKind == 0u)
	{
		ClearGrid(i);
	}
	else if (passKind == 1u)
	{
		InsertSoldier(i);
	}
	else
	{
		QueryNearestHostile(i);
	}
}
