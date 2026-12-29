#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d11.h>
#include <dxgi.h>
#include <d3dcompiler.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <math.h>

static bool CompileShader(const char *src, const char *entry, const char *target, ID3DBlob **out) {
    ID3DBlob *err = nullptr;
    HRESULT hr = D3DCompile(src, strlen(src), nullptr, nullptr, nullptr, entry, target, 0, 0, out, &err);
    if (FAILED(hr)) {
        printf("  Shader compile FAILED (%s/%s): %s\n", entry, target, err ? (const char *)err->GetBufferPointer() : "");
        if (err) err->Release();
        return false;
    }
    if (err) err->Release();
    return true;
}

static bool ReadPixel(ID3D11Device *dev, ID3D11DeviceContext *ctx, ID3D11Texture2D *tex, UINT x, UINT y, uint8_t outRgba[4]) {
    D3D11_TEXTURE2D_DESC td = {};
    tex->GetDesc(&td);
    td.Usage = D3D11_USAGE_STAGING;
    td.BindFlags = 0;
    td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    td.MiscFlags = 0;
    ID3D11Texture2D *st = nullptr;
    HRESULT hr = dev->CreateTexture2D(&td, nullptr, &st);
    if (FAILED(hr)) { printf("  Create staging failed hr=0x%08lX\n", (unsigned long)hr); return false; }
    ctx->CopyResource(st, tex);
    D3D11_MAPPED_SUBRESOURCE map = {};
    hr = ctx->Map(st, 0, D3D11_MAP_READ, 0, &map);
    if (FAILED(hr)) { st->Release(); printf("  Map staging failed hr=0x%08lX\n", (unsigned long)hr); return false; }
    const uint8_t *p = (const uint8_t *)map.pData + y * map.RowPitch + x * 4;
    // B8G8R8A8_UNORM -> RGBA
    outRgba[0] = p[2]; outRgba[1] = p[1]; outRgba[2] = p[0]; outRgba[3] = p[3];
    ctx->Unmap(st, 0);
    st->Release();
    return true;
}

static bool Near(int v, int exp, int tol) { return v >= exp - tol && v <= exp + tol; }

// Shared fullscreen quad VS (CW in D3D11 NDC, plus optional depth in CB)
static const char *g_quadVS =
    "cbuffer CB : register(b0) { float4 zAndPad; };\n"
    "struct VSOut { float4 pos : SV_Position; float2 uv : TEXCOORD0; };\n"
    "VSOut main(uint vid : SV_VertexID) {\n"
    "  VSOut o;\n"
    "  float2 p = float2((vid == 1 || vid == 3) ? 1.0 : 0.0, (vid == 0 || vid == 1) ? 1.0 : 0.0);\n"
    "  o.pos = float4(p.x * 2.0 - 1.0, p.y * 2.0 - 1.0, zAndPad.x, 1.0);\n"
    "  o.uv = float2(p.x, 1.0 - p.y);\n"
    "  return o;\n"
    "}\n";

static const char *g_sample2DPS =
    "Texture2D tex : register(t0);\n"
    "SamplerState smp : register(s0);\n"
    "float4 main(float4 pos : SV_Position, float2 uv : TEXCOORD0) : SV_Target {\n"
    "  return tex.Sample(smp, uv);\n"
    "}\n";

static const char *g_constPS =
    "cbuffer C : register(b0) { float4 color; };\n"
    "float4 main(float4 pos : SV_Position, float2 uv : TEXCOORD0) : SV_Target {\n"
    "  return color;\n"
    "}\n";

static bool CreateOutRT(ID3D11Device *dev, UINT w, UINT h, ID3D11Texture2D **outTex, ID3D11RenderTargetView **outRtv) {
    D3D11_TEXTURE2D_DESC td = {};
    td.Width = w; td.Height = h; td.MipLevels = 1; td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    if (FAILED(dev->CreateTexture2D(&td, nullptr, outTex))) return false;
    if (FAILED(dev->CreateRenderTargetView(*outTex, nullptr, outRtv))) return false;
    return true;
}

static ID3D11Buffer *CreateCB(ID3D11Device *dev, float a, float b, float c, float d) {
    float data[4] = { a, b, c, d };
    D3D11_BUFFER_DESC bd = {};
    bd.ByteWidth = 16; bd.Usage = D3D11_USAGE_DEFAULT; bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    D3D11_SUBRESOURCE_DATA sd = { data, 0, 0 };
    ID3D11Buffer *cb = nullptr;
    dev->CreateBuffer(&bd, &sd, &cb);
    return cb;
}

static void WarmupAndDraw(ID3D11DeviceContext *ctx, ID3D11RenderTargetView *rtv, const float clr[4], UINT w, UINT h) {
    D3D11_VIEWPORT vp = { 0, 0, (float)w, (float)h, 0, 1 };
    ctx->RSSetViewports(1, &vp);
    ctx->OMSetRenderTargets(1, &rtv, nullptr);
    for (int i = 0; i < 6; i++) {
        ctx->ClearRenderTargetView(rtv, clr);
        ctx->Draw(4, 0);
        if (i < 5) { ctx->Flush(); Sleep(5); }
    }
}

struct BcCase {
    const char *name;
    DXGI_FORMAT texFmt;
    DXGI_FORMAT srvFmt;
    const uint8_t *block;
    UINT blockBytes;
    int expR, expG, expB;
};

static bool RunBcSubcase(ID3D11Device *dev, ID3D11DeviceContext *ctx, ID3D11VertexShader *quadVS,
                         ID3D11PixelShader *samplePS, ID3D11Buffer *cbZ0, ID3D11SamplerState *smp,
                         ID3D11Texture2D *outTex, ID3D11RenderTargetView *outRtv,
                         const BcCase &tc, int uploadMode) {
    const UINT W = 64, H = 64, bx = W / 4, by = H / 4;
    const UINT pitch = bx * tc.blockBytes;
    uint8_t *buf = (uint8_t *)malloc(pitch * by);
    for (UINT i = 0; i < bx * by; i++) memcpy(buf + i * tc.blockBytes, tc.block, tc.blockBytes);

    D3D11_TEXTURE2D_DESC td = {};
    td.Width = W; td.Height = H; td.MipLevels = 1; td.ArraySize = 1;
    td.Format = tc.texFmt; td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT; td.BindFlags = D3D11_BIND_SHADER_RESOURCE;

    ID3D11Texture2D *tex = nullptr;
    HRESULT hr = E_FAIL;
    if (uploadMode == 0) { // pInitialData
        D3D11_SUBRESOURCE_DATA sd = { buf, pitch, 0 };
        hr = dev->CreateTexture2D(&td, &sd, &tex);
    } else if (uploadMode == 1) { // Staging -> CopyResource
        hr = dev->CreateTexture2D(&td, nullptr, &tex);
        if (SUCCEEDED(hr)) {
            D3D11_TEXTURE2D_DESC sd = td;
            sd.Usage = D3D11_USAGE_STAGING; sd.BindFlags = 0; sd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            ID3D11Texture2D *stg = nullptr;
            D3D11_SUBRESOURCE_DATA init = { buf, pitch, 0 };
            hr = dev->CreateTexture2D(&sd, &init, &stg);
            if (SUCCEEDED(hr)) {
                ctx->CopyResource(tex, stg);
                stg->Release();
            }
        }
    } else { // UpdateSubresource
        hr = dev->CreateTexture2D(&td, nullptr, &tex);
        if (SUCCEEDED(hr)) ctx->UpdateSubresource(tex, 0, nullptr, buf, pitch, 0);
    }
    free(buf);
    if (FAILED(hr) || !tex) {
        printf("  [T1] %s mode=%d Create/Upload FAILED hr=0x%08lX\n", tc.name, uploadMode, (unsigned long)hr);
        return false;
    }

    D3D11_SHADER_RESOURCE_VIEW_DESC srvd = {};
    srvd.Format = tc.srvFmt;
    srvd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    srvd.Texture2D.MostDetailedMip = 0; srvd.Texture2D.MipLevels = 1;
    ID3D11ShaderResourceView *srv = nullptr;
    hr = dev->CreateShaderResourceView(tex, &srvd, &srv);
    if (FAILED(hr)) {
        tex->Release();
        printf("  [T1] %s mode=%d CreateSRV FAILED hr=0x%08lX\n", tc.name, uploadMode, (unsigned long)hr);
        return false;
    }

    ctx->VSSetShader(quadVS, nullptr, 0);
    ctx->GSSetShader(nullptr, nullptr, 0);
    ctx->PSSetShader(samplePS, nullptr, 0);
    ctx->VSSetConstantBuffers(0, 1, &cbZ0);
    ctx->PSSetSamplers(0, 1, &smp);
    ctx->PSSetShaderResources(0, 1, &srv);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    const float clr[4] = { 0, 0, 0, 1 };
    WarmupAndDraw(ctx, outRtv, clr, 64, 64);

    uint8_t px[4] = {};
    bool ok = ReadPixel(dev, ctx, outTex, 32, 32, px) &&
              Near(px[0], tc.expR, 45) && Near(px[1], tc.expG, 45) && Near(px[2], tc.expB, 45);
    const char *mname = uploadMode == 0 ? "initData" : (uploadMode == 1 ? "stagingCopy" : "updateSub");
    printf("  [T1] %s %-11s RGBA=(%u,%u,%u,%u) exp~(%d,%d,%d) %s\n",
           tc.name, mname, px[0], px[1], px[2], px[3], tc.expR, tc.expG, tc.expB, ok ? "PASS" : "FAIL");
    ID3D11ShaderResourceView *nullSrv = nullptr;
    ctx->PSSetShaderResources(0, 1, &nullSrv);
    srv->Release(); tex->Release();
    return ok;
}

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    printf("=== UE4.27 D3D11 Diagnostic Suite (panDXVK) ===\n");

    D3D_FEATURE_LEVEL req = D3D_FEATURE_LEVEL_11_0, got = D3D_FEATURE_LEVEL_9_1;
    ID3D11Device *dev = nullptr;
    ID3D11DeviceContext *ctx = nullptr;
    HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0,
                                   &req, 1, D3D11_SDK_VERSION, &dev, &got, &ctx);
    if (FAILED(hr)) { printf("D3D11CreateDevice FAILED hr=0x%08lX\n", (unsigned long)hr); return 1; }

    IDXGIDevice *dd = nullptr; IDXGIAdapter *ad = nullptr;
    if (SUCCEEDED(dev->QueryInterface(__uuidof(IDXGIDevice), (void **)&dd)) && SUCCEEDED(dd->GetAdapter(&ad))) {
        DXGI_ADAPTER_DESC desc = {};
        if (SUCCEEDED(ad->GetDesc(&desc))) {
            char name[256] = {};
            WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, name, 255, nullptr, nullptr);
            printf("ADAPTER=\"%s\" FeatureLevel=0x%X\n", name, (unsigned)got);
        }
        ad->Release(); dd->Release();
    }

    ID3DBlob *vsB = nullptr, *smpPsB = nullptr, *cstPsB = nullptr;
    if (!CompileShader(g_quadVS, "main", "vs_5_0", &vsB) ||
        !CompileShader(g_sample2DPS, "main", "ps_5_0", &smpPsB) ||
        !CompileShader(g_constPS, "main", "ps_5_0", &cstPsB)) return 2;

    ID3D11VertexShader *quadVS = nullptr;
    ID3D11PixelShader *samplePS = nullptr, *constPS = nullptr;
    dev->CreateVertexShader(vsB->GetBufferPointer(), vsB->GetBufferSize(), nullptr, &quadVS);
    dev->CreatePixelShader(smpPsB->GetBufferPointer(), smpPsB->GetBufferSize(), nullptr, &samplePS);
    dev->CreatePixelShader(cstPsB->GetBufferPointer(), cstPsB->GetBufferSize(), nullptr, &constPS);
    vsB->Release(); smpPsB->Release(); cstPsB->Release();

    D3D11_RASTERIZER_DESC rsd = {};
    rsd.FillMode = D3D11_FILL_SOLID; rsd.CullMode = D3D11_CULL_NONE; rsd.DepthClipEnable = TRUE;
    ID3D11RasterizerState *rs = nullptr;
    dev->CreateRasterizerState(&rsd, &rs);
    ctx->RSSetState(rs);

    D3D11_SAMPLER_DESC smd = {};
    smd.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
    smd.AddressU = smd.AddressV = smd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    smd.MaxLOD = D3D11_FLOAT32_MAX;
    ID3D11SamplerState *smp = nullptr;
    dev->CreateSamplerState(&smd, &smp);

    ID3D11Buffer *cbZ0 = CreateCB(dev, 0.0f, 0.0f, 0.0f, 0.0f);
    ID3D11Buffer *cbZ05 = CreateCB(dev, 0.5f, 0.0f, 0.0f, 0.0f);

    ID3D11Texture2D *outTex = nullptr; ID3D11RenderTargetView *outRtv = nullptr;
    if (!CreateOutRT(dev, 64, 64, &outTex, &outRtv)) return 3;

    // ------------------------------------------------------------------
    // T1: BC_TYPELESS_SRGB (initData, staging->CopyResource, UpdateSubresource)
    // ------------------------------------------------------------------
    printf("\n--- T1: BC_TYPELESS_SRGB ---\n");
    const uint8_t bc1Green[8] = { 0xE0, 0x07, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 };
    // BC3 solid cyan (alpha=255, RGB565=0x07FF)
    const uint8_t bc3Cyan[16] = { 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                                  0xFF, 0x07, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 };
    // BC7 mode 6 solid red (255,0,0,255)
    const uint8_t bc7Red[16]  = { 0xC0, 0xFF, 0x1F, 0x00, 0x00, 0x00, 0xFE, 0xFF,
                                  0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 };
    BcCase cases[] = {
        { "BC1_TYPELESS->SRGB", DXGI_FORMAT_BC1_TYPELESS, DXGI_FORMAT_BC1_UNORM_SRGB, bc1Green, 8,   0, 255,   0 },
        { "BC3_TYPELESS->SRGB", DXGI_FORMAT_BC3_TYPELESS, DXGI_FORMAT_BC3_UNORM_SRGB, bc3Cyan, 16,   0, 255, 255 },
        { "BC7_TYPELESS->SRGB", DXGI_FORMAT_BC7_TYPELESS, DXGI_FORMAT_BC7_UNORM_SRGB, bc7Red,  16, 255,   0,   0 },
    };
    int t1 = 1;
    for (int i = 0; i < 3; i++) {
        for (int m = 0; m < 3; m++) {
            if (!RunBcSubcase(dev, ctx, quadVS, samplePS, cbZ0, smp, outTex, outRtv, cases[i], m)) t1 = 0;
        }
    }

    // ------------------------------------------------------------------
    // T2: HDR_RT (R11G11B10_FLOAT & R16G16B16A16_FLOAT)
    // ------------------------------------------------------------------
    printf("\n--- T2: HDR_RT ---\n");
    int t2 = 1;
    DXGI_FORMAT hdrFmts[2] = { DXGI_FORMAT_R11G11B10_FLOAT, DXGI_FORMAT_R16G16B16A16_FLOAT };
    const char *hdrNames[2] = { "R11G11B10_FLOAT", "R16G16B16A16_FLOAT" };
    ID3D11Buffer *cbHdr = CreateCB(dev, 0.8f, 0.4f, 0.2f, 1.0f);
    for (int i = 0; i < 2; i++) {
        D3D11_TEXTURE2D_DESC td = {};
        td.Width = 64; td.Height = 64; td.MipLevels = 1; td.ArraySize = 1;
        td.Format = hdrFmts[i]; td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        ID3D11Texture2D *ht = nullptr; ID3D11RenderTargetView *hrtv = nullptr; ID3D11ShaderResourceView *hsrv = nullptr;
        hr = dev->CreateTexture2D(&td, nullptr, &ht);
        if (FAILED(hr) || FAILED(dev->CreateRenderTargetView(ht, nullptr, &hrtv)) ||
            FAILED(dev->CreateShaderResourceView(ht, nullptr, &hsrv))) {
            printf("  [T2] %s Create FAILED hr=0x%08lX\n", hdrNames[i], (unsigned long)hr);
            t2 = 0;
            if (hsrv) hsrv->Release(); if (hrtv) hrtv->Release(); if (ht) ht->Release();
            continue;
        }
        ctx->VSSetShader(quadVS, nullptr, 0); ctx->GSSetShader(nullptr, nullptr, 0);
        ctx->PSSetShader(constPS, nullptr, 0);
        ctx->VSSetConstantBuffers(0, 1, &cbZ0);
        ctx->PSSetConstantBuffers(0, 1, &cbHdr);
        const float clr[4] = { 0, 0, 0, 0 };
        WarmupAndDraw(ctx, hrtv, clr, 64, 64);

        ctx->OMSetRenderTargets(1, &outRtv, nullptr);
        ctx->PSSetShader(samplePS, nullptr, 0);
        ctx->PSSetShaderResources(0, 1, &hsrv);
        ctx->PSSetSamplers(0, 1, &smp);
        const float clr2[4] = { 0, 0, 0, 1 };
        WarmupAndDraw(ctx, outRtv, clr2, 64, 64);
        uint8_t px[4] = {};
        bool ok = ReadPixel(dev, ctx, outTex, 32, 32, px) &&
                  Near(px[0], 204, 10) && Near(px[1], 102, 10) && Near(px[2], 51, 10);
        printf("  [T2] %-18s RGBA=(%u,%u,%u,%u) exp~(204,102,51) %s\n",
               hdrNames[i], px[0], px[1], px[2], px[3], ok ? "PASS" : "FAIL");
        if (!ok) t2 = 0;
        ID3D11ShaderResourceView *nullSrv = nullptr;
        ctx->PSSetShaderResources(0, 1, &nullSrv);
        hsrv->Release(); hrtv->Release(); ht->Release();
    }
    cbHdr->Release();

    // ------------------------------------------------------------------
    // T3: 3D_LUT_GS (UE4 CombineLUTs WriteToSliceVS + WriteToSliceGS)
    // ------------------------------------------------------------------
    printf("\n--- T3: 3D_LUT_GS ---\n");
    int t3 = 0;
    const char *lutVS =
        "struct VSOut { float4 pos : SV_Position; uint slice : TEXCOORD0; };\n"
        "VSOut main(uint vid : SV_VertexID, uint iid : SV_InstanceID) {\n"
        "  VSOut o;\n"
        "  float2 p = float2((vid == 1 || vid == 3) ? 1.0 : 0.0, (vid == 0 || vid == 1) ? 1.0 : 0.0);\n"
        "  o.pos = float4(p.x * 2.0 - 1.0, p.y * 2.0 - 1.0, 0.0, 1.0);\n"
        "  o.slice = iid;\n"
        "  return o;\n"
        "}\n";
    const char *lutGS =
        "struct VSOut { float4 pos : SV_Position; uint slice : TEXCOORD0; };\n"
        "struct GSOut { float4 pos : SV_Position; uint rtIndex : SV_RenderTargetArrayIndex; };\n"
        "[maxvertexcount(3)]\n"
        "void main(triangle VSOut input[3], inout TriangleStream<GSOut> stream) {\n"
        "  [unroll] for (uint i = 0; i < 3; i++) {\n"
        "    GSOut o;\n"
        "    o.pos = input[i].pos;\n"
        "    o.rtIndex = input[i].slice;\n"
        "    stream.Append(o);\n"
        "  }\n"
        "  stream.RestartStrip();\n"
        "}\n";
    const char *lutPS =
        "float4 main(float4 pos : SV_Position) : SV_Target { return float4(0.5, 1.0, 0.25, 1.0); }\n";
    const char *sample3DPS =
        "Texture3D tex3 : register(t0);\n"
        "SamplerState smp : register(s0);\n"
        "float4 main(float4 pos : SV_Position, float2 uv : TEXCOORD0) : SV_Target {\n"
        "  float w = (uv.x < 0.5) ? 0.015625 : 0.5;\n"
        "  return tex3.Sample(smp, float3(0.5, 0.5, w));\n"
        "}\n";
    ID3DBlob *lvsB = nullptr, *lgsB = nullptr, *lpsB = nullptr, *s3dB = nullptr;
    if (CompileShader(lutVS, "main", "vs_5_0", &lvsB) &&
        CompileShader(lutGS, "main", "gs_5_0", &lgsB) &&
        CompileShader(lutPS, "main", "ps_5_0", &lpsB) &&
        CompileShader(sample3DPS, "main", "ps_5_0", &s3dB)) {
        ID3D11VertexShader *lvs = nullptr; ID3D11GeometryShader *lgs = nullptr;
        ID3D11PixelShader *lps = nullptr, *s3d = nullptr;
        hr = dev->CreateVertexShader(lvsB->GetBufferPointer(), lvsB->GetBufferSize(), nullptr, &lvs);
        HRESULT hrGs = dev->CreateGeometryShader(lgsB->GetBufferPointer(), lgsB->GetBufferSize(), nullptr, &lgs);
        dev->CreatePixelShader(lpsB->GetBufferPointer(), lpsB->GetBufferSize(), nullptr, &lps);
        dev->CreatePixelShader(s3dB->GetBufferPointer(), s3dB->GetBufferSize(), nullptr, &s3d);
        printf("  [T3] CreateGeometryShader hr=0x%08lX\n", (unsigned long)hrGs);

        D3D11_TEXTURE3D_DESC t3d = {};
        t3d.Width = 32; t3d.Height = 32; t3d.Depth = 32; t3d.MipLevels = 1;
        t3d.Format = DXGI_FORMAT_R10G10B10A2_UNORM;
        t3d.Usage = D3D11_USAGE_DEFAULT;
        t3d.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        ID3D11Texture3D *lutTex = nullptr;
        ID3D11RenderTargetView *lutRtv = nullptr;
        ID3D11ShaderResourceView *lutSrv = nullptr;
        hr = dev->CreateTexture3D(&t3d, nullptr, &lutTex);
        if (SUCCEEDED(hr) && SUCCEEDED(hrGs) &&
            SUCCEEDED(dev->CreateRenderTargetView(lutTex, nullptr, &lutRtv)) &&
            SUCCEEDED(dev->CreateShaderResourceView(lutTex, nullptr, &lutSrv))) {
            D3D11_VIEWPORT vp32 = { 0, 0, 32, 32, 0, 1 };
            ctx->RSSetViewports(1, &vp32);
            ctx->OMSetRenderTargets(1, &lutRtv, nullptr);
            ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
            ctx->VSSetShader(lvs, nullptr, 0);
            ctx->GSSetShader(lgs, nullptr, 0);
            ctx->PSSetShader(lps, nullptr, 0);
            const float zClr[4] = { 0, 0, 0, 0 };
            for (int i = 0; i < 6; i++) {
                ctx->ClearRenderTargetView(lutRtv, zClr);
                ctx->DrawInstanced(4, 32, 0, 0);
                if (i < 5) { ctx->Flush(); Sleep(5); }
            }

            ctx->OMSetRenderTargets(1, &outRtv, nullptr);
            ctx->VSSetShader(quadVS, nullptr, 0);
            ctx->GSSetShader(nullptr, nullptr, 0);
            ctx->PSSetShader(s3d, nullptr, 0);
            ctx->VSSetConstantBuffers(0, 1, &cbZ0);
            ctx->PSSetShaderResources(0, 1, &lutSrv);
            ctx->PSSetSamplers(0, 1, &smp);
            const float clr2[4] = { 0, 0, 0, 1 };
            WarmupAndDraw(ctx, outRtv, clr2, 64, 64);

            uint8_t px0[4] = {}, px16[4] = {};
            bool ok0 = ReadPixel(dev, ctx, outTex, 16, 32, px0) &&
                       Near(px0[0], 128, 12) && Near(px0[1], 255, 12) && Near(px0[2], 64, 12);
            bool ok16 = ReadPixel(dev, ctx, outTex, 48, 32, px16) &&
                        Near(px16[0], 128, 12) && Near(px16[1], 255, 12) && Near(px16[2], 64, 12);
            t3 = (ok0 && ok16) ? 1 : 0;
            printf("  [T3] 3D LUT slice0  RGBA=(%u,%u,%u,%u) exp~(128,255,64) %s\n",
                   px0[0], px0[1], px0[2], px0[3], ok0 ? "PASS" : "FAIL");
            printf("  [T3] 3D LUT slice16 RGBA=(%u,%u,%u,%u) exp~(128,255,64) %s\n",
                   px16[0], px16[1], px16[2], px16[3], ok16 ? "PASS" : "FAIL");
            ID3D11ShaderResourceView *nullSrv = nullptr;
            ctx->PSSetShaderResources(0, 1, &nullSrv);
        } else {
            printf("  [T3] Setup/GS FAILED hr=0x%08lX hrGs=0x%08lX\n", (unsigned long)hr, (unsigned long)hrGs);
        }
        if (lutSrv) lutSrv->Release(); if (lutRtv) lutRtv->Release(); if (lutTex) lutTex->Release();
        if (s3d) s3d->Release(); if (lps) lps->Release(); if (lgs) lgs->Release(); if (lvs) lvs->Release();
    }
    if (lvsB) lvsB->Release(); if (lgsB) lgsB->Release(); if (lpsB) lpsB->Release(); if (s3dB) s3dB->Release();

    // ------------------------------------------------------------------
    // T4: CS_EXPOSURE (RWTexture2D R16G16B16A16_FLOAT + RWStructuredBuffer<float>)
    // ------------------------------------------------------------------
    printf("\n--- T4: CS_EXPOSURE ---\n");
    int t4 = 0;
    const char *csSrc =
        "RWTexture2D<float4> outTex : register(u0);\n"
        "RWStructuredBuffer<float> outBuf : register(u1);\n"
        "[numthreads(8,8,1)]\n"
        "void main(uint3 dtid : SV_DispatchThreadID) {\n"
        "  outTex[dtid.xy] = float4(0.9, 0.6, 0.3, 1.0);\n"
        "  if (dtid.x == 0 && dtid.y == 0) outBuf[0] = 0.75;\n"
        "}\n";
    const char *csSamplePS =
        "Texture2D<float4> tex : register(t0);\n"
        "StructuredBuffer<float> buf : register(t1);\n"
        "SamplerState smp : register(s0);\n"
        "float4 main(float4 pos : SV_Position, float2 uv : TEXCOORD0) : SV_Target {\n"
        "  return float4(tex.Sample(smp, uv).rgb * buf[0], 1.0);\n"
        "}\n";
    ID3DBlob *csB = nullptr, *csPsB = nullptr;
    if (CompileShader(csSrc, "main", "cs_5_0", &csB) && CompileShader(csSamplePS, "main", "ps_5_0", &csPsB)) {
        ID3D11ComputeShader *cs = nullptr; ID3D11PixelShader *ps = nullptr;
        dev->CreateComputeShader(csB->GetBufferPointer(), csB->GetBufferSize(), nullptr, &cs);
        dev->CreatePixelShader(csPsB->GetBufferPointer(), csPsB->GetBufferSize(), nullptr, &ps);

        D3D11_TEXTURE2D_DESC td = {};
        td.Width = 64; td.Height = 64; td.MipLevels = 1; td.ArraySize = 1;
        td.Format = DXGI_FORMAT_R16G16B16A16_FLOAT; td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE;
        ID3D11Texture2D *uTex = nullptr; ID3D11UnorderedAccessView *uavT = nullptr; ID3D11ShaderResourceView *srvT = nullptr;
        dev->CreateTexture2D(&td, nullptr, &uTex);
        dev->CreateUnorderedAccessView(uTex, nullptr, &uavT);
        dev->CreateShaderResourceView(uTex, nullptr, &srvT);

        D3D11_BUFFER_DESC bd = {};
        bd.ByteWidth = 16; bd.Usage = D3D11_USAGE_DEFAULT;
        bd.BindFlags = D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE;
        bd.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED; bd.StructureByteStride = 4;
        ID3D11Buffer *uBuf = nullptr; ID3D11UnorderedAccessView *uavB = nullptr; ID3D11ShaderResourceView *srvB = nullptr;
        dev->CreateBuffer(&bd, nullptr, &uBuf);
        dev->CreateUnorderedAccessView(uBuf, nullptr, &uavB);
        dev->CreateShaderResourceView(uBuf, nullptr, &srvB);

        if (uavT && uavB && srvT && srvB && cs && ps) {
            ctx->CSSetShader(cs, nullptr, 0);
            ID3D11UnorderedAccessView *uavs[2] = { uavT, uavB };
            ctx->CSSetUnorderedAccessViews(0, 2, uavs, nullptr);
            ctx->Dispatch(8, 8, 1);
            ID3D11UnorderedAccessView *nullU[2] = { nullptr, nullptr };
            ctx->CSSetUnorderedAccessViews(0, 2, nullU, nullptr);

            ctx->VSSetShader(quadVS, nullptr, 0); ctx->GSSetShader(nullptr, nullptr, 0);
            ctx->PSSetShader(ps, nullptr, 0);
            ctx->VSSetConstantBuffers(0, 1, &cbZ0);
            ID3D11ShaderResourceView *srvs[2] = { srvT, srvB };
            ctx->PSSetShaderResources(0, 2, srvs);
            ctx->PSSetSamplers(0, 1, &smp);
            const float clr[4] = { 0, 0, 0, 1 };
            WarmupAndDraw(ctx, outRtv, clr, 64, 64);

            uint8_t px[4] = {};
            // 0.9*0.75=0.675 (172), 0.6*0.75=0.45 (115), 0.3*0.75=0.225 (57)
            t4 = ReadPixel(dev, ctx, outTex, 32, 32, px) &&
                 Near(px[0], 172, 12) && Near(px[1], 115, 12) && Near(px[2], 57, 12);
            printf("  [T4] CS RWTexture+RWBuf RGBA=(%u,%u,%u,%u) exp~(172,115,57) %s\n",
                   px[0], px[1], px[2], px[3], t4 ? "PASS" : "FAIL");
            ID3D11ShaderResourceView *nullS[2] = { nullptr, nullptr };
            ctx->PSSetShaderResources(0, 2, nullS);
        }
        if (srvB) srvB->Release(); if (uavB) uavB->Release(); if (uBuf) uBuf->Release();
        if (srvT) srvT->Release(); if (uavT) uavT->Release(); if (uTex) uTex->Release();
        if (ps) ps->Release(); if (cs) cs->Release();
    }
    if (csB) csB->Release(); if (csPsB) csPsB->Release();

    // ------------------------------------------------------------------
    // T5: MRT_REVZ (4 MRTs + R32G8X24_TYPELESS Reverse-Z depth DSV/SRV)
    // ------------------------------------------------------------------
    printf("\n--- T5: MRT_REVZ ---\n");
    int t5 = 0;
    const char *mrtPS =
        "struct PSOut { float4 c0:SV_Target0; float4 c1:SV_Target1; float4 c2:SV_Target2; float4 c3:SV_Target3; };\n"
        "PSOut main(float4 pos:SV_Position) {\n"
        "  PSOut o;\n"
        "  o.c0 = float4(1.0, 0.0, 0.0, 1.0);\n"
        "  o.c1 = float4(0.0, 1.0, 0.0, 1.0);\n"
        "  o.c2 = float4(0.0, 0.0, 1.0, 1.0);\n"
        "  o.c3 = float4(0.5, 0.5, 0.5, 1.0);\n"
        "  return o;\n"
        "}\n";
    const char *lightPS =
        "Texture2D t0:register(t0); Texture2D t1:register(t1); Texture2D t2:register(t2);\n"
        "Texture2D t3:register(t3); Texture2D<float> tD:register(t4);\n"
        "SamplerState smp:register(s0);\n"
        "float4 main(float4 pos:SV_Position, float2 uv:TEXCOORD0) : SV_Target {\n"
        "  float r = t0.Sample(smp, uv).r * t3.Sample(smp, uv).r * 2.0;\n"
        "  float g = t1.Sample(smp, uv).g * tD.Sample(smp, uv) * 2.0;\n"
        "  float b = t2.Sample(smp, uv).b;\n"
        "  return float4(r, g, b, 1.0);\n"
        "}\n";
    ID3DBlob *mPsB = nullptr, *lgPsB = nullptr;
    if (CompileShader(mrtPS, "main", "ps_5_0", &mPsB) && CompileShader(lightPS, "main", "ps_5_0", &lgPsB)) {
        ID3D11PixelShader *mPs = nullptr, *lgPs = nullptr;
        dev->CreatePixelShader(mPsB->GetBufferPointer(), mPsB->GetBufferSize(), nullptr, &mPs);
        dev->CreatePixelShader(lgPsB->GetBufferPointer(), lgPsB->GetBufferSize(), nullptr, &lgPs);

        DXGI_FORMAT mFmts[4] = {
            DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R10G10B10A2_UNORM,
            DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R11G11B10_FLOAT
        };
        ID3D11Texture2D *mTex[4] = {}; ID3D11RenderTargetView *mRtv[4] = {}; ID3D11ShaderResourceView *mSrv[4] = {};
        bool okSetup = true;
        for (int i = 0; i < 4; i++) {
            D3D11_TEXTURE2D_DESC td = {};
            td.Width = 64; td.Height = 64; td.MipLevels = 1; td.ArraySize = 1;
            td.Format = mFmts[i]; td.SampleDesc.Count = 1;
            td.Usage = D3D11_USAGE_DEFAULT; td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
            if (FAILED(dev->CreateTexture2D(&td, nullptr, &mTex[i])) ||
                FAILED(dev->CreateRenderTargetView(mTex[i], nullptr, &mRtv[i])) ||
                FAILED(dev->CreateShaderResourceView(mTex[i], nullptr, &mSrv[i]))) okSetup = false;
        }
        D3D11_TEXTURE2D_DESC dtd = {};
        dtd.Width = 64; dtd.Height = 64; dtd.MipLevels = 1; dtd.ArraySize = 1;
        dtd.Format = DXGI_FORMAT_R32G8X24_TYPELESS; dtd.SampleDesc.Count = 1;
        dtd.Usage = D3D11_USAGE_DEFAULT; dtd.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
        ID3D11Texture2D *dTex = nullptr; ID3D11DepthStencilView *dsv = nullptr; ID3D11ShaderResourceView *dSrv = nullptr;
        D3D11_DEPTH_STENCIL_VIEW_DESC dsvd = {};
        dsvd.Format = DXGI_FORMAT_D32_FLOAT_S8X24_UINT; dsvd.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
        D3D11_SHADER_RESOURCE_VIEW_DESC dsrvd = {};
        dsrvd.Format = DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS; dsrvd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        dsrvd.Texture2D.MipLevels = 1;
        if (FAILED(dev->CreateTexture2D(&dtd, nullptr, &dTex)) ||
            FAILED(dev->CreateDepthStencilView(dTex, &dsvd, &dsv)) ||
            FAILED(dev->CreateShaderResourceView(dTex, &dsrvd, &dSrv))) okSetup = false;

        D3D11_DEPTH_STENCIL_DESC dsd = {};
        dsd.DepthEnable = TRUE; dsd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
        dsd.DepthFunc = D3D11_COMPARISON_GREATER_EQUAL;
        ID3D11DepthStencilState *dss = nullptr;
        dev->CreateDepthStencilState(&dsd, &dss);

        if (okSetup && dss) {
            D3D11_VIEWPORT vp = { 0, 0, 64, 64, 0, 1 };
            ctx->RSSetViewports(1, &vp);
            ctx->OMSetRenderTargets(4, mRtv, dsv);
            ctx->OMSetDepthStencilState(dss, 0);
            ctx->VSSetShader(quadVS, nullptr, 0); ctx->GSSetShader(nullptr, nullptr, 0);
            ctx->PSSetShader(mPs, nullptr, 0);
            ctx->VSSetConstantBuffers(0, 1, &cbZ05);
            const float zClr[4] = { 0, 0, 0, 0 };
            for (int i = 0; i < 6; i++) {
                for (int r = 0; r < 4; r++) ctx->ClearRenderTargetView(mRtv[r], zClr);
                ctx->ClearDepthStencilView(dsv, D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 0.0f, 0);
                ctx->Draw(4, 0);
                if (i < 5) { ctx->Flush(); Sleep(5); }
            }

            ctx->OMSetDepthStencilState(nullptr, 0);
            ctx->OMSetRenderTargets(1, &outRtv, nullptr);
            ctx->PSSetShader(lgPs, nullptr, 0);
            ID3D11ShaderResourceView *allS[5] = { mSrv[0], mSrv[1], mSrv[2], mSrv[3], dSrv };
            ctx->PSSetShaderResources(0, 5, allS);
            ctx->PSSetSamplers(0, 1, &smp);
            const float clr[4] = { 0, 0, 0, 1 };
            WarmupAndDraw(ctx, outRtv, clr, 64, 64);

            uint8_t px[4] = {};
            // R = 1.0*0.5*2 = 1.0 (255), G = 1.0*0.5*2 = 1.0 (255), B = 1.0 (255)
            t5 = ReadPixel(dev, ctx, outTex, 32, 32, px) &&
                 Near(px[0], 255, 12) && Near(px[1], 255, 12) && Near(px[2], 255, 12);
            printf("  [T5] 4xMRT+RevZ(0.5) RGBA=(%u,%u,%u,%u) exp~(255,255,255) %s\n",
                   px[0], px[1], px[2], px[3], t5 ? "PASS" : "FAIL");
            ID3D11ShaderResourceView *null5[5] = {};
            ctx->PSSetShaderResources(0, 5, null5);
        } else {
            printf("  [T5] MRT/Depth setup FAILED\n");
        }
        if (dss) dss->Release();
        if (dSrv) dSrv->Release(); if (dsv) dsv->Release(); if (dTex) dTex->Release();
        for (int i = 0; i < 4; i++) {
            if (mSrv[i]) mSrv[i]->Release();
            if (mRtv[i]) mRtv[i]->Release();
            if (mTex[i]) mTex[i]->Release();
        }
        if (lgPs) lgPs->Release(); if (mPs) mPs->Release();
    }
    if (mPsB) mPsB->Release(); if (lgPsB) lgPsB->Release();

    printf("\nSUMMARY: T1=%d T2=%d T3=%d T4=%d T5=%d\n", t1, t2, t3, t4, t5);

    outRtv->Release(); outTex->Release();
    cbZ05->Release(); cbZ0->Release();
    smp->Release(); rs->Release();
    constPS->Release(); samplePS->Release(); quadVS->Release();
    ctx->Release(); dev->Release();
    return (t1 && t2 && t3 && t4 && t5) ? 0 : 10;
}
