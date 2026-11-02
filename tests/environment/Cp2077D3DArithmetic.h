#pragma once
// SM5 arithmetic probe on the same hardware, independent of the GL reference.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <d3d11.h>
#include <d3dcompiler.h>
#include <dxgi1_2.h>
#include <wrl/client.h>
#undef near
#undef far
using Microsoft::WRL::ComPtr;
struct RainD3DArithmetic {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<ID3D11ComputeShader> shader;
    explicit RainD3DArithmetic(const std::filesystem::path& path) {
        ComPtr<IDXGIFactory1> factory;CHECK(SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))));
        ComPtr<IDXGIAdapter1> adapter;
        const std::string vendor=reinterpret_cast<const char*>(glGetString(GL_VENDOR));
        const UINT vendorId=vendor.find("NVIDIA")!=std::string::npos?0x10de:vendor.find("Intel")!=std::string::npos?0x8086:0x1002;
        for(UINT i=0;factory->EnumAdapters1(i,&adapter)!=DXGI_ERROR_NOT_FOUND;++i) {
            DXGI_ADAPTER_DESC1 desc{};adapter->GetDesc1(&desc);
            if(!(desc.Flags&DXGI_ADAPTER_FLAG_SOFTWARE)&&desc.VendorId==vendorId) break;
            adapter.Reset();
        }
        CHECK(adapter);D3D_FEATURE_LEVEL level;
        CHECK(SUCCEEDED(D3D11CreateDevice(adapter.Get(),D3D_DRIVER_TYPE_UNKNOWN,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&device,&level,&context)));
        std::string body=read(path);
        const auto replace=[&](const std::string& from,const std::string& to) {std::size_t at=0;while((at=body.find(from,at))!=std::string::npos){body.replace(at,from.size(),to);at+=to.size();}};
        for(const auto& pair:{std::pair<std::string,std::string>{"ivec2","int2"},{"uvec4","uint4"},{"vec2","float2"},{"vec3","float3"},{"vec4","float4"},{"fract(","frac("},{"mix(","lerp("},{"uintBitsToFloat(","asfloat("}}) replace(pair.first,pair.second);
        for(const auto& value:{"0","31","63"}) replace(std::string("int2(")+value+")",std::string("int2(")+value+","+value+")");
        replace("CP_OUTPUT","result[id*2]=float4(rainWorld,rainScalar);result[id*2+1]=float4(rainCover,rainClip.w,rainQ,0);");
        const std::string source=R"HLSL(
struct Input {float3 position;float3 anchor;float opacity;float group;};
StructuredBuffer<Input> vertices:register(t0);
StructuredBuffer<float> palette:register(t1);
Texture2D<float4> wind:register(t2);
RWStructuredBuffer<float4> result:register(u0);
cbuffer Constants:register(b0) {float4x4 vp;float mode;uint count;float2 unused;};
#define CP_MODE mode
#define CP_ANCHOR vertices[id].anchor
#define CP_POSITION vertices[id].position
#define CP_OPACITY vertices[id].opacity
#define CP_GROUP vertices[id].group
#define CP_DATA(i) palette[i]
#define CP_TEXEL(p) wind.Load(int3(p,0))
// These fixtures exercise the CPU-packed legacy map, not the native raster producer.
#define CP_RAINMAP(p) 1.0
#define CP_PROJECT(p) mul(vp,float4(p,1))
[numthreads(64,1,1)] void main(uint3 dispatch:SV_DispatchThreadID) {
uint id=dispatch.x;if(id>=count) return;
)HLSL"+body+"\n}";
        ComPtr<ID3DBlob> code,errors;
        const HRESULT compiled=D3DCompile(source.data(),source.size(),"rain-arithmetic",nullptr,nullptr,"main","cs_5_0",D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&errors);
        if(FAILED(compiled)) throw std::runtime_error(errors?std::string(static_cast<const char*>(errors->GetBufferPointer()),errors->GetBufferSize()):"D3D probe compile failed");
        CHECK(SUCCEEDED(device->CreateComputeShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&shader)));
    }
    std::vector<std::array<float,8>> run(const Recorder::Draw& draw,const glm::mat4& vp,float mode) {
        struct Input {glm::vec3 position,anchor;float opacity,group;};static_assert(sizeof(Input)==32);
        std::vector<Input> input;input.reserve(draw.vertices.size());
        for(const auto& v:draw.vertices) input.push_back({{v.x,v.y,v.z},{v.nx,v.ny,v.nz},v.sourceUv1U,v.sourceUv1V});
        const auto buffer=[&](UINT size,UINT stride,UINT bind,const void* data) {
            D3D11_BUFFER_DESC desc{};desc.ByteWidth=size;desc.BindFlags=bind;desc.Usage=D3D11_USAGE_DEFAULT;
            if(stride){desc.MiscFlags=D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;desc.StructureByteStride=stride;}
            D3D11_SUBRESOURCE_DATA initial{};initial.pSysMem=data;ComPtr<ID3D11Buffer> result;
            CHECK(SUCCEEDED(device->CreateBuffer(&desc,data?&initial:nullptr,&result)));return result;
        };
        auto vertexBuffer=buffer(UINT(input.size()*sizeof(Input)),sizeof(Input),D3D11_BIND_SHADER_RESOURCE,input.data());
        auto paletteBuffer=buffer(UINT(draw.data.size()*4),4,D3D11_BIND_SHADER_RESOURCE,draw.data.data());
        auto output=buffer(UINT(input.size()*32),16,D3D11_BIND_UNORDERED_ACCESS,nullptr);
        ComPtr<ID3D11ShaderResourceView> vertexView,paletteView,windView;ComPtr<ID3D11UnorderedAccessView> outputView;
        CHECK(SUCCEEDED(device->CreateShaderResourceView(vertexBuffer.Get(),nullptr,&vertexView)));
        CHECK(SUCCEEDED(device->CreateShaderResourceView(paletteBuffer.Get(),nullptr,&paletteView)));
        CHECK(SUCCEEDED(device->CreateUnorderedAccessView(output.Get(),nullptr,&outputView)));
        D3D11_TEXTURE2D_DESC desc{};desc.Width=desc.Height=64;desc.MipLevels=desc.ArraySize=1;desc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;desc.SampleDesc.Count=1;desc.Usage=D3D11_USAGE_DEFAULT;desc.BindFlags=D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA pixels{};pixels.pSysMem=draw.wind.data();pixels.SysMemPitch=256;
        ComPtr<ID3D11Texture2D> windTexture;CHECK(SUCCEEDED(device->CreateTexture2D(&desc,&pixels,&windTexture)));
        CHECK(SUCCEEDED(device->CreateShaderResourceView(windTexture.Get(),nullptr,&windView)));
        struct Constants {glm::mat4 vp;float mode;UINT count;float unused[2];};static_assert(sizeof(Constants)==80);
        const Constants constants{vp,mode,UINT(input.size()),{0,0}};auto constantBuffer=buffer(sizeof(constants),0,D3D11_BIND_CONSTANT_BUFFER,&constants);
        ID3D11ShaderResourceView* views[]{vertexView.Get(),paletteView.Get(),windView.Get()};
        ID3D11Buffer* cb=constantBuffer.Get();ID3D11UnorderedAccessView* uav=outputView.Get();
        context->CSSetShader(shader.Get(),nullptr,0);context->CSSetShaderResources(0,3,views);context->CSSetConstantBuffers(0,1,&cb);context->CSSetUnorderedAccessViews(0,1,&uav,nullptr);
        context->Dispatch(UINT((input.size()+63)/64),1,1);
        D3D11_BUFFER_DESC readDesc{};output->GetDesc(&readDesc);readDesc.BindFlags=readDesc.MiscFlags=readDesc.StructureByteStride=0;readDesc.Usage=D3D11_USAGE_STAGING;readDesc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Buffer> staging;CHECK(SUCCEEDED(device->CreateBuffer(&readDesc,nullptr,&staging)));context->CopyResource(staging.Get(),output.Get());
        D3D11_MAPPED_SUBRESOURCE mapped{};CHECK(SUCCEEDED(context->Map(staging.Get(),0,D3D11_MAP_READ,0,&mapped)));
        std::vector<std::array<float,8>> result(input.size());std::memcpy(result.data(),mapped.pData,result.size()*32);context->Unmap(staging.Get(),0);
        context->ClearState();return result;
    }
};
