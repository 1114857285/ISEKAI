// Included by EffectsRenderer.cpp to share its D3D12 upload/state helpers.
// This lane is deliberately independent of both legacy fallback billboards and
// the procedural indirect GPU particle pool. No GPU readback or cube substitution.
namespace {
struct SourceInstance {
	XMFLOAT3 origin, right, up, forward;
	XMFLOAT4 color, material;
};
static_assert(sizeof(SourceInstance) == 80 && sizeof(VfxSource::Vertex) == 20);

ID3D12Resource* SourceUpload(UINT64 bytes, const char* name) {
	const auto heap = InitD3D12HeapProperties(D3D12_HEAP_TYPE_UPLOAD);
	const auto desc = MakeBufferDesc(bytes);
	ID3D12Resource* buffer = nullptr;
	if (FAILED(GetDirect3DDevice()->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,
		D3D12_RESOURCE_STATE_GENERIC_READ,nullptr,IID_PPV_ARGS(&buffer)))) return nullptr;
	RegisterGpuResource(buffer,GpuResourceCategory::UploadBuffer,GpuResourceOwnerKind::FeatureOwned,bytes,name);
	return buffer;
}

ID3D12PipelineState* SourcePipeline(ID3D12RootSignature* root, DXGI_FORMAT format) {
	auto* program = GPUProgram::GetGPUProgram(L"Res/effects_source_surface_vs.hlsl",L"Res/effects_source_surface_ps.hlsl");
	if (!program) return nullptr;
	constexpr auto vertex = D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA;
	constexpr auto instance = D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA;
	const D3D12_INPUT_ELEMENT_DESC layout[] = {
		{"POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,0,0,vertex,0},
		{"TEXCOORD",0,DXGI_FORMAT_R32G32_FLOAT,0,12,vertex,0},
		{"POSITION",1,DXGI_FORMAT_R32G32B32_FLOAT,1,offsetof(SourceInstance,origin),instance,1},
		{"NORMAL",0,DXGI_FORMAT_R32G32B32_FLOAT,1,offsetof(SourceInstance,right),instance,1},
		{"NORMAL",1,DXGI_FORMAT_R32G32B32_FLOAT,1,offsetof(SourceInstance,up),instance,1},
		{"NORMAL",2,DXGI_FORMAT_R32G32B32_FLOAT,1,offsetof(SourceInstance,forward),instance,1},
		{"COLOR",0,DXGI_FORMAT_R32G32B32A32_FLOAT,1,offsetof(SourceInstance,color),instance,1},
		{"TEXCOORD",1,DXGI_FORMAT_R32G32B32A32_FLOAT,1,offsetof(SourceInstance,material),instance,1}
	};
	D3D12_GRAPHICS_PIPELINE_STATE_DESC d{};
	d.pRootSignature=root; d.VS=program->mVertexShader; d.PS=program->mFragmentShader;
	d.InputLayout={layout,_countof(layout)}; d.BlendState=MakeAlphaBlendDesc(); d.SampleMask=UINT_MAX;
	d.RasterizerState=MakeRasterizerDesc(); d.DepthStencilState=MakeDepthStencilDesc();
	d.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE; d.NumRenderTargets=1;
	d.RTVFormats[0]=format == DXGI_FORMAT_UNKNOWN ? GetBackBufferFormat() : format; d.SampleDesc.Count=1;
	ID3D12PipelineState* pso=nullptr;
	if (FAILED(GetDirect3DDevice()->CreateGraphicsPipelineState(&d,IID_PPV_ARGS(&pso)))) return nullptr;
	RegisterGpuResource(pso,GpuResourceCategory::PipelineState,GpuResourceOwnerKind::FeatureOwned,0,"Effects.SourceSurfacePso");
	return pso;
}
}

void EffectsRenderer::DrawSourceSurfaces(const RenderFrameContext& ctx, const EffectsSystem& effects,
	ID3D12DescriptorHeap* graphicsHeap) {
	const auto& live = effects.GetSourceSurfaces();
	if (live.empty()) return;
	if (!mSourcePso) mSourcePso = SourcePipeline(mRootSignature, ctx.colorFormat);
	if (!mSourcePso) return;
	const UINT stride = GetDirect3DDevice()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);

	// Cache both successes and failures; source artifacts are immutable within a graph run.
	auto geometry = [&](const std::string& key) -> int {
		for (size_t i=0;i<mSourceGeometry.size();++i) if (mSourceGeometry[i].key==key)
			return mSourceGeometry[i].buffer ? static_cast<int>(i) : -1;
		if (mSourceGeometry.size() >= kSourceTextureCapacity) return -1;
		auto& g=mSourceGeometry.emplace_back(); g.key=key;
		VfxSource::Geometry quad;
		const VfxSource::Geometry* source=nullptr;
		if (key.empty()) {
			quad.vertices={{{-0.5f,-0.5f,0},{0,1}},{{-0.5f,0.5f,0},{0,0}},{{0.5f,0.5f,0},{1,0}},{{0.5f,-0.5f,0},{1,1}}};
			quad.indices={0,1,2,0,2,3}; quad.lo={-0.5f,-0.5f,0}; quad.hi={0.5f,0.5f,0}; source=&quad;
		} else if (!(source=VfxSource::VerifiedGeometry(key))) {
			printf("[Effects] Source mesh rejected (no proxy): %s\n",key.c_str()); return -1;
		}
		const auto& mesh=*source;
		const UINT vb=static_cast<UINT>(mesh.vertices.size()*sizeof(VfxSource::Vertex));
		const UINT ib=static_cast<UINT>(mesh.indices.size()*sizeof(unsigned int));
		g.buffer=SourceUpload(vb+ib,"Effects.ImmutableSourceGeometry");
		if (!g.buffer) return -1;
		void* mapped=nullptr; const D3D12_RANGE read{0,0};
		if (FAILED(g.buffer->Map(0,&read,&mapped))) {
			DeferredReleaseAndNull(g.buffer,"Effects.SourceGeometry.MapFailed"); return -1;
		}
		memcpy(mapped,mesh.vertices.data(),vb);
		memcpy(static_cast<unsigned char*>(mapped)+vb,mesh.indices.data(),ib);
		g.buffer->Unmap(0,nullptr);
		const auto base=g.buffer->GetGPUVirtualAddress();
		g.vertices={base,vb,sizeof(VfxSource::Vertex)}; g.indices={base+vb,ib,DXGI_FORMAT_R32_UINT};
		g.indexCount=static_cast<UINT>(mesh.indices.size()); g.localMin=mesh.lo; g.localMax=mesh.hi;
		if (!key.empty()) printf("[Effects] Source geometry bound vertices=%zu triangles=%u meters=(%.4f,%.4f,%.4f) %s\n",
			mesh.vertices.size(),g.indexCount/3,g.localMax[0]-g.localMin[0],g.localMax[1]-g.localMin[1],g.localMax[2]-g.localMin[2],key.c_str());
		return static_cast<int>(mSourceGeometry.size()-1);
	};
	auto texture = [&](const std::string& key) -> int {
		for (size_t i=0;i<mSourceTextures.size();++i) if (mSourceTextures[i].key==key)
			return mSourceTextures[i].texture ? static_cast<int>(i) : -1;
		if (mSourceTextures.size()>=kSourceTextureCapacity) return -1;
		auto& t=mSourceTextures.emplace_back(); t.key=key;
		if (!NiagaraLocal::VerifiedBlob(key,false)) return -1;
		ImageData* image=LoadImageDataFromFile(std::filesystem::path(key).c_str());
		if (!image) return -1;
		DXGI_FORMAT format=DXGI_FORMAT_UNKNOWN;
		if (image->mImageWidth <= 4096 && image->mImageHeight <= 4096 &&
			(image->mDXGI_FORMAT==DXGI_FORMAT_R8G8B8A8_UNORM || image->mDXGI_FORMAT==DXGI_FORMAT_B8G8R8A8_UNORM))
			t.texture=CreateTexture2DFromImageDataWithMips(ctx.cmd,image,format,TextureMipGenerationMode::SrgbColor);
		free(image->mPixelData); delete image;
		if (!t.texture) { printf("[Effects] Source texture rejected: %s\n",key.c_str()); return -1; }
		const UINT i=static_cast<UINT>(mSourceTextures.size()-1);
		const auto cpuSlot=OffsetCpuHandle(mAtlasSrvHeap->GetCPUDescriptorHandleForHeapStart(),stride,kEffectsSrvCount+i);
		WriteTexture2DSrv(t.texture,format,cpuSlot);
		// A newly discovered source fills a previously unused slot in this
		// recording's owned heap. Existing draw descriptors are never rewritten.
		const auto liveSlot=OffsetCpuHandle(graphicsHeap->GetCPUDescriptorHandleForHeapStart(),stride,kEffectsSrvCount+i);
		GetDirect3DDevice()->CopyDescriptorsSimple(1,liveSlot,cpuSlot,D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
		printf("[Effects] Source texture bound independentSRV=%u %s\n",kEffectsSrvCount+i,key.c_str());
		return static_cast<int>(i);
	};
	const XMMATRIX inv = XMMatrixInverse(nullptr,ctx.camera->mViewMatrix);
	XMFLOAT3 right{},up{},forward{};
	XMStoreFloat3(&right,XMVector3Normalize(inv.r[0]));
	XMStoreFloat3(&up,XMVector3Normalize(inv.r[1]));
	XMStoreFloat3(&forward,XMVector3Normalize(inv.r[2]));
	struct Packet { int geo, tex; float depth; size_t sequence; SourceInstance data; };
	// Fixed bounds; no heap allocation per submitted particle or frame.
	std::array<Packet,EffectSourceSurface::Capacity> packets; size_t count=0;
	for (const auto& p : live) {
		const int geo=geometry(p.mesh ? p.meshPath : std::string{});
		if (geo<0) continue;
		const bool untextured=p.diagnostic || p.gameplayVeil;
		const int tex=untextured ? -1 : texture(p.texturePath);
		if (tex<0 && !untextured) continue;
		const float age=std::clamp(p.age/p.lifetime,0.f,1.f);
		const auto scale=p.DrawScale(age);
		const auto color=(p.curves && !p.curves->color.Empty()) ? p.curves->color.Evaluate(age) : p.factor;
		auto r=p.mesh || p.worldPlane ? p.right : right;
		auto u=p.mesh || p.worldPlane ? p.up : up;
		auto f=p.mesh || p.worldPlane ? p.forward : forward;
		const float c=std::cos(p.angle),s=std::sin(p.angle);
		const auto axis=p.mesh ? f : u;
		const auto rotated=Add3(Scale3(axis,c),Scale3(r,-s));
		r=Add3(Scale3(r,c),Scale3(axis,s));
		if (p.mesh) f=rotated; else u=rotated;
		auto& out=packets[count++];
		out.geo=geo; out.tex=tex; out.depth=Dot3(p.position,forward); out.sequence=count;
		out.data={p.position,Scale3(r,scale.x),Scale3(u,scale.y),Scale3(f,scale.z),color,
			{p.alphaCutoff,p.gameplayVeil?2.f:p.diagnostic?1.f:0.f,p.opaque?1.f:0.f,p.twoSided?1.f:0.f}};
	}
	if (!count) return;
	std::sort(packets.begin(),packets.begin()+count,[](const Packet& a,const Packet& b){
		return a.depth==b.depth ? a.sequence<b.sequence : a.depth>b.depth;
	});
	const size_t bytes = count * sizeof(SourceInstance);
	const auto upload = UploadManager::AllocateTransient(bytes, alignof(SourceInstance));
	if (!upload) return;
	auto* mapped = reinterpret_cast<SourceInstance*>(upload.cpuAddress);
	for (size_t i = 0; i < count; ++i) mapped[i] = packets[i].data;
	D3D12_VERTEX_BUFFER_VIEW instances{upload.gpuAddress,static_cast<UINT>(bytes),sizeof(SourceInstance)};
	ctx.cmd->SetPipelineState(mSourcePso);
	for (size_t first=0;first<count;) {
		size_t end=first+1;
		while(end<count && packets[end].geo==packets[first].geo && packets[end].tex==packets[first].tex) ++end;
		const auto& g=mSourceGeometry[packets[first].geo];
		auto handle=graphicsHeap->GetGPUDescriptorHandleForHeapStart();
		// Diagnostic uses an already valid descriptor and never samples it.
		if (packets[first].tex>=0) handle.ptr+=static_cast<UINT64>(kEffectsSrvCount+packets[first].tex)*stride;
		ctx.cmd->SetGraphicsRootDescriptorTable(2,handle);
		const D3D12_VERTEX_BUFFER_VIEW views[]={g.vertices,instances};
		ctx.cmd->IASetVertexBuffers(0,2,views); ctx.cmd->IASetIndexBuffer(&g.indices);
		ctx.cmd->DrawIndexedInstanced(g.indexCount,static_cast<UINT>(end-first),0,0,static_cast<UINT>(first));
		if (g.key.empty()) mLastSourceSprites+=end-first; else mLastSourceMeshTriangles+=(end-first)*(g.indexCount/3);
		mLastVertexCount+=(end-first)*g.indexCount;
		first=end;
	}
	TraceEffectsRendererPhase("Draw.sourceIndexedTriangles",mLastSourceMeshTriangles);
	TraceEffectsRendererPhase("Draw.sourceSprites",mLastSourceSprites);
	if (ctx.commandStateCache) ctx.commandStateCache->Reset();
}
void EffectsRenderer::ReleaseSourceSurfaces() {
	for(auto& g:mSourceGeometry) DeferredReleaseAndNull(g.buffer,"Effects.ImmutableSourceGeometry");
	for(auto& t:mSourceTextures) DeferredReleaseAndNull(t.texture,"Effects.SourceTexture");
	mSourceGeometry.clear();
	mSourceTextures.clear();
}
