#pragma once
// Exercise the production SM5 pixel helper, including derivatives and mip loads.
struct RainD3DPixels {
    RainD3DArithmetic gpu;
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11Texture2D> target,staging;
    ComPtr<ID3D11RenderTargetView> rtv;
    ComPtr<ID3D11ShaderResourceView> maskView,depthView;
    ComPtr<ID3D11Buffer> constants;
    ComPtr<ID3D11RasterizerState> raster;
    ComPtr<ID3D11SamplerState> linearClamp,linearRepeat;
    explicit RainD3DPixels(const std::filesystem::path& path):gpu(path.parent_path()/"cp2077_motion.glsl") {
        const std::string declarations=R"HLSL(
cbuffer Constants:register(b0) {float2 uv;float payload,time;float gradient,bias,mode,mipProbe;};
struct PSIn {float4 pos:SV_POSITION;float2 uv:TEXCOORD0;float4 col:COLOR;float3 generated:TEXCOORD4;float2 sourceUv1:TEXCOORD5;float2 sourceUv2:TEXCOORD6;};
Texture2D gTex:register(t0);Texture2D gLightProjectionTex:register(t6);
SamplerState gSampCC:register(s0);SamplerState gSampRR:register(s1);
SamplerState gLinearCC:register(s10);SamplerState gLinearRR:register(s11);
#define uMaterialRect1U bias
#define uLightProjectionUvRowU float4(bias,1,-0.1,0)
#define uMaterialMode mode
#define uMaterialTimeSec time
#define uMaterialRect0U 1.0f
#define uMaterialRect0V -0.1f
)HLSL";
        const std::string vertex=declarations+R"HLSL(
PSIn main(uint id:SV_VertexID) {PSIn o;float2 p=float2((id<<1)&2,id&2);o.pos=float4(p*2-1,0,1)*float(id+1);o.uv=uv;o.col=1;o.sourceUv1=float2(0.6,0.9);o.sourceUv2=float2(5,1);o.generated=float3(asuint(payload)&65535u,asuint(payload)>>16,0);return o;}
)HLSL";
        const std::string pixel=declarations+read(path)+R"HLSL(
float4 main(PSIn i):SV_TARGET {if(mipProbe>0.5) return cp2077Mask(uv+(i.pos.xy-0.5)*gradient,true,mode==243);i.pos.xy=0;return cp2077Rain(i);}
)HLSL";
        const auto compile=[&](const std::string& source,const char* profile) {
            ComPtr<ID3DBlob> code,errors;const auto hr=D3DCompile(source.data(),source.size(),"rain-pixels",nullptr,nullptr,"main",profile,D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&errors);
            if(FAILED(hr)) throw std::runtime_error(errors?std::string(static_cast<const char*>(errors->GetBufferPointer()),errors->GetBufferSize()):"D3D pixel compile failed");return code;
        };
        auto code=compile(vertex,"vs_5_0");CHECK(SUCCEEDED(gpu.device->CreateVertexShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&vs)));
        code=compile(pixel,"ps_5_0");CHECK(SUCCEEDED(gpu.device->CreatePixelShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&ps)));
        D3D11_TEXTURE2D_DESC desc{};desc.Width=desc.Height=desc.MipLevels=desc.ArraySize=desc.SampleDesc.Count=1;desc.Format=DXGI_FORMAT_R32G32B32A32_FLOAT;desc.BindFlags=D3D11_BIND_RENDER_TARGET;
        CHECK(SUCCEEDED(gpu.device->CreateTexture2D(&desc,nullptr,&target)));CHECK(SUCCEEDED(gpu.device->CreateRenderTargetView(target.Get(),nullptr,&rtv)));
        desc.BindFlags=0;desc.Usage=D3D11_USAGE_STAGING;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;CHECK(SUCCEEDED(gpu.device->CreateTexture2D(&desc,nullptr,&staging)));
        desc.Usage=D3D11_USAGE_DEFAULT;desc.CPUAccessFlags=0;desc.BindFlags=D3D11_BIND_SHADER_RESOURCE;desc.Format=DXGI_FORMAT_R32_FLOAT;
        const float depth=1;D3D11_SUBRESOURCE_DATA initial{&depth,4,0};ComPtr<ID3D11Texture2D> depthTexture;
        CHECK(SUCCEEDED(gpu.device->CreateTexture2D(&desc,&initial,&depthTexture)));CHECK(SUCCEEDED(gpu.device->CreateShaderResourceView(depthTexture.Get(),nullptr,&depthView)));
        D3D11_SAMPLER_DESC sampler{};sampler.Filter=D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        sampler.AddressU=sampler.AddressV=sampler.AddressW=D3D11_TEXTURE_ADDRESS_CLAMP;sampler.MaxLOD=D3D11_FLOAT32_MAX;sampler.MaxAnisotropy=1;
        CHECK(SUCCEEDED(gpu.device->CreateSamplerState(&sampler,&linearClamp)));
        sampler.AddressU=sampler.AddressV=sampler.AddressW=D3D11_TEXTURE_ADDRESS_WRAP;
        CHECK(SUCCEEDED(gpu.device->CreateSamplerState(&sampler,&linearRepeat)));
        D3D11_BUFFER_DESC cb{};cb.ByteWidth=32;cb.BindFlags=D3D11_BIND_CONSTANT_BUFFER;CHECK(SUCCEEDED(gpu.device->CreateBuffer(&cb,nullptr,&constants)));
        D3D11_RASTERIZER_DESC rd{};rd.FillMode=D3D11_FILL_SOLID;rd.CullMode=D3D11_CULL_NONE;rd.DepthClipEnable=TRUE;CHECK(SUCCEEDED(gpu.device->CreateRasterizerState(&rd,&raster)));
    }
    void mask(const std::string& bytes,bool nearRain) {
        D3D11_TEXTURE2D_DESC desc{};desc.Width=nearRain?128:1024;desc.Height=nearRain?128:512;desc.MipLevels=nearRain?8:11;desc.ArraySize=desc.SampleDesc.Count=1;desc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;desc.BindFlags=D3D11_BIND_SHADER_RESOURCE;
        std::vector<D3D11_SUBRESOURCE_DATA> initial;std::size_t offset=0;
        for(UINT level=0;level<desc.MipLevels;++level) {const UINT w=std::max(1u,desc.Width>>level),h=std::max(1u,desc.Height>>level);initial.push_back({bytes.data()+offset,w*4,0});offset+=w*h*4;}
        CHECK(offset==bytes.size());ComPtr<ID3D11Texture2D> texture;CHECK(SUCCEEDED(gpu.device->CreateTexture2D(&desc,initial.data(),&texture)));maskView.Reset();CHECK(SUCCEEDED(gpu.device->CreateShaderResourceView(texture.Get(),nullptr,&maskView)));
    }
    std::array<float,4> run(glm::vec2 uv,float payload,float time,bool nearRain,float gradient=0,float bias=-2.0625f,bool mipProbe=false) {
        const std::array<float,8> data{uv.x,uv.y,payload,time,gradient,bias,nearRain?243.f:244.f,mipProbe?1.f:0.f};gpu.context->UpdateSubresource(constants.Get(),0,nullptr,data.data(),0,0);
        ID3D11SamplerState* samplers[]{linearClamp.Get(),linearRepeat.Get()};gpu.context->PSSetSamplers(10,2,samplers);
        ID3D11Buffer* cb=constants.Get();gpu.context->VSSetConstantBuffers(0,1,&cb);gpu.context->PSSetConstantBuffers(0,1,&cb);
        ID3D11ShaderResourceView* mask=maskView.Get();ID3D11ShaderResourceView* depth=depthView.Get();gpu.context->PSSetShaderResources(0,1,&mask);gpu.context->PSSetShaderResources(6,1,&depth);
        ID3D11RenderTargetView* view=rtv.Get();gpu.context->OMSetRenderTargets(1,&view,nullptr);gpu.context->RSSetState(raster.Get());const D3D11_VIEWPORT viewport{0,0,1,1,0,1};gpu.context->RSSetViewports(1,&viewport);
        gpu.context->VSSetShader(vs.Get(),nullptr,0);gpu.context->PSSetShader(ps.Get(),nullptr,0);gpu.context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        const float clear[4]{};gpu.context->ClearRenderTargetView(rtv.Get(),clear);gpu.context->Draw(3,0);gpu.context->CopyResource(staging.Get(),target.Get());
        D3D11_MAPPED_SUBRESOURCE mapped{};CHECK(SUCCEEDED(gpu.context->Map(staging.Get(),0,D3D11_MAP_READ,0,&mapped)));std::array<float,4> result;std::memcpy(result.data(),mapped.pData,16);gpu.context->Unmap(staging.Get(),0);return result;
    }
};
