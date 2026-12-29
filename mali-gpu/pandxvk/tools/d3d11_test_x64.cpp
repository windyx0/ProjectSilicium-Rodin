#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d11.h>
#include <dxgi.h>
#include <d3dcompiler.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <math.h>

static const char *g_vsSrc =
    "struct VSOut { float4 pos : SV_Position; float2 uv : TEXCOORD0; };\n"
    "cbuffer CB : register(b0) { float4 offset; };\n"
    "VSOut main(uint vid : SV_VertexID) {\n"
    "  VSOut o;\n"
    "  float2 p = float2((vid == 1 || vid == 3) ? 1.0 : 0.0, (vid == 0 || vid == 1) ? 1.0 : 0.0);\n"
    "  float x = lerp(offset.x, offset.z, p.x);\n"
    "  float y = lerp(offset.y, offset.w, p.y);\n"
    "  o.pos = float4(x, y, 0.0, 1.0);\n"
    "  o.uv = p;\n"
    "  return o;\n"
    "}\n";

static const char *g_psSrc =
    "Texture2D tex : register(t0);\n"
    "SamplerState smp : register(s0);\n"
    "float4 main(float4 pos : SV_Position, float2 uv : TEXCOORD0) : SV_Target {\n"
    "  return tex.Sample(smp, uv);\n"
    "}\n";

static LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_DESTROY) { PostQuitMessage(0); return 0; }
    return DefWindowProcW(h, m, w, l);
}

static double NowMs() {
    static LARGE_INTEGER freq = {};
    if (!freq.QuadPart) QueryPerformanceFrequency(&freq);
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return (double)t.QuadPart * 1000.0 / (double)freq.QuadPart;
}

static ID3D11ShaderResourceView *CreateSolidRgbaSRV(
    ID3D11Device *dev, uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    const UINT W = 64, H = 64;
    uint32_t *data = (uint32_t *)malloc(W * H * 4);
    uint32_t px = (uint32_t)r | ((uint32_t)g << 8) | ((uint32_t)b << 16) | ((uint32_t)a << 24);
    for (UINT i = 0; i < W * H; i++)
        data[i] = px;

    D3D11_TEXTURE2D_DESC td = {};
    td.Width = W; td.Height = H; td.MipLevels = 1; td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_IMMUTABLE;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;

    D3D11_SUBRESOURCE_DATA sd = {};
    sd.pSysMem = data;
    sd.SysMemPitch = W * 4;

    ID3D11Texture2D *tex = nullptr;
    HRESULT hr = dev->CreateTexture2D(&td, &sd, &tex);
    free(data);
    if (FAILED(hr)) {
        printf("CreateTexture2D(RGBA) FAILED hr=0x%08lX\n", (unsigned long)hr);
        return nullptr;
    }
    ID3D11ShaderResourceView *srv = nullptr;
    hr = dev->CreateShaderResourceView(tex, nullptr, &srv);
    tex->Release();
    if (FAILED(hr)) {
        printf("CreateSRV(RGBA) FAILED hr=0x%08lX\n", (unsigned long)hr);
        return nullptr;
    }
    return srv;
}

static ID3D11ShaderResourceView *CreateSolidCompressedSRV(
    ID3D11Device *dev, DXGI_FORMAT fmt, const uint8_t *block, UINT blockBytes)
{
    const UINT W = 64, H = 64;
    const UINT blocksX = W / 4, blocksY = H / 4;
    const UINT rowPitch = blocksX * blockBytes;
    uint8_t *data = (uint8_t *)malloc(rowPitch * blocksY);
    for (UINT i = 0; i < blocksX * blocksY; i++)
        memcpy(data + i * blockBytes, block, blockBytes);

    D3D11_TEXTURE2D_DESC td = {};
    td.Width = W; td.Height = H; td.MipLevels = 1; td.ArraySize = 1;
    td.Format = fmt;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_IMMUTABLE;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;

    D3D11_SUBRESOURCE_DATA sd = {};
    sd.pSysMem = data;
    sd.SysMemPitch = rowPitch;

    ID3D11Texture2D *tex = nullptr;
    HRESULT hr = dev->CreateTexture2D(&td, &sd, &tex);
    free(data);
    if (FAILED(hr)) {
        printf("CreateTexture2D(fmt=%d) FAILED hr=0x%08lX\n", (int)fmt, (unsigned long)hr);
        return nullptr;
    }
    ID3D11ShaderResourceView *srv = nullptr;
    hr = dev->CreateShaderResourceView(tex, nullptr, &srv);
    tex->Release();
    if (FAILED(hr)) {
        printf("CreateSRV(fmt=%d) FAILED hr=0x%08lX\n", (int)fmt, (unsigned long)hr);
        return nullptr;
    }
    return srv;
}

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    printf("=== DirectX 11 (panDXVK ARM64EC) Test ===\n");

    WNDCLASSW wc = {};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"MT6899D3D11Test";
    RegisterClassW(&wc);

    RECT wr = { 0, 0, 1280, 720 };
    AdjustWindowRect(&wr, WS_OVERLAPPEDWINDOW, FALSE);
    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"MT6899 D3D11 Test",
                                WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                                0, 0, wr.right - wr.left, wr.bottom - wr.top,
                                nullptr, nullptr, wc.hInstance, nullptr);
    if (!hwnd) { printf("CreateWindow FAILED\n"); return 1; }

    DXGI_SWAP_CHAIN_DESC scd = {};
    scd.BufferCount = 2;
    scd.BufferDesc.Width = 1280;
    scd.BufferDesc.Height = 720;
    scd.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    scd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    scd.OutputWindow = hwnd;
    scd.SampleDesc.Count = 1;
    scd.Windowed = TRUE;
    scd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    D3D_FEATURE_LEVEL reqFL = D3D_FEATURE_LEVEL_11_0;
    D3D_FEATURE_LEVEL gotFL = D3D_FEATURE_LEVEL_9_1;
    ID3D11Device *dev = nullptr;
    ID3D11DeviceContext *ctx = nullptr;
    IDXGISwapChain *sc = nullptr;

    HRESULT hr = D3D11CreateDeviceAndSwapChain(
        nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0,
        &reqFL, 1, D3D11_SDK_VERSION, &scd, &sc, &dev, &gotFL, &ctx);
    if (FAILED(hr)) {
        printf("D3D11CreateDeviceAndSwapChain FAILED hr=0x%08lX\n", (unsigned long)hr);
        return 2;
    }

    IDXGIDevice *dxgiDev = nullptr;
    IDXGIAdapter *adapter = nullptr;
    if (SUCCEEDED(dev->QueryInterface(__uuidof(IDXGIDevice), (void **)&dxgiDev)) &&
        SUCCEEDED(dxgiDev->GetAdapter(&adapter))) {
        DXGI_ADAPTER_DESC desc = {};
        if (SUCCEEDED(adapter->GetDesc(&desc))) {
            char nameA[256] = {};
            WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, nameA, sizeof(nameA) - 1, nullptr, nullptr);
            printf("ADAPTER=\"%s\" VendorId=0x%04X DeviceId=0x%04X DedVRAM=%lluMB FeatureLevel=0x%X\n",
                   nameA, desc.VendorId, desc.DeviceId,
                   (unsigned long long)(desc.DedicatedVideoMemory / (1024ULL * 1024ULL)),
                   (unsigned)gotFL);
        }
        adapter->Release();
        dxgiDev->Release();
    }

    ID3D11Texture2D *backbuf = nullptr;
    sc->GetBuffer(0, __uuidof(ID3D11Texture2D), (void **)&backbuf);
    ID3D11RenderTargetView *rtv = nullptr;
    dev->CreateRenderTargetView(backbuf, nullptr, &rtv);

    ID3DBlob *vsb = nullptr, *psb = nullptr, *errb = nullptr;
    hr = D3DCompile(g_vsSrc, strlen(g_vsSrc), nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, &vsb, &errb);
    if (FAILED(hr)) { printf("VS compile failed: %s\n", errb ? (char*)errb->GetBufferPointer() : ""); return 3; }
    hr = D3DCompile(g_psSrc, strlen(g_psSrc), nullptr, nullptr, nullptr, "main", "ps_5_0", 0, 0, &psb, &errb);
    if (FAILED(hr)) { printf("PS compile failed: %s\n", errb ? (char*)errb->GetBufferPointer() : ""); return 4; }

    ID3D11VertexShader *vs = nullptr;
    ID3D11PixelShader *ps = nullptr;
    dev->CreateVertexShader(vsb->GetBufferPointer(), vsb->GetBufferSize(), nullptr, &vs);
    dev->CreatePixelShader(psb->GetBufferPointer(), psb->GetBufferSize(), nullptr, &ps);
    vsb->Release(); psb->Release();

    D3D11_BUFFER_DESC cbd = {};
    cbd.ByteWidth = 16;
    cbd.Usage = D3D11_USAGE_DYNAMIC;
    cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    ID3D11Buffer *cb = nullptr;
    dev->CreateBuffer(&cbd, nullptr, &cb);

    D3D11_SAMPLER_DESC smd = {};
    smd.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
    smd.AddressU = smd.AddressV = smd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    smd.MaxLOD = D3D11_FLOAT32_MAX;
    ID3D11SamplerState *smp = nullptr;
    dev->CreateSamplerState(&smd, &smp);

    // BC1 solid green (RGB565=0x07E0, c1=0, idx=0)
    const uint8_t bc1Green[8] = { 0xE0, 0x07, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 };
    // BC7 mode 6 solid red (255,0,0,255)
    const uint8_t bc7Red[16] = { 0xC0, 0xFF, 0x1F, 0x00, 0x00, 0x00, 0xFE, 0xFF, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 };

    ID3D11ShaderResourceView *srvCtrl = CreateSolidRgbaSRV(dev, 255, 255, 0, 255);
    ID3D11ShaderResourceView *srvBc1 = CreateSolidCompressedSRV(dev, DXGI_FORMAT_BC1_UNORM, bc1Green, 8);
    ID3D11ShaderResourceView *srvBc7 = CreateSolidCompressedSRV(dev, DXGI_FORMAT_BC7_UNORM, bc7Red, 16);
    if (!srvCtrl || !srvBc1 || !srvBc7) return 5;

    D3D11_RASTERIZER_DESC rd = {};
    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_NONE;
    rd.DepthClipEnable = TRUE;
    ID3D11RasterizerState *rs = nullptr;
    hr = dev->CreateRasterizerState(&rd, &rs);
    if (FAILED(hr)) { printf("CreateRasterizerState FAILED hr=0x%08lX\n", (unsigned long)hr); return 5; }
    ctx->RSSetState(rs);

    D3D11_TEXTURE2D_DESC bbDesc = {};
    backbuf->GetDesc(&bbDesc);
    D3D11_VIEWPORT vp = { 0, 0, (float)bbDesc.Width, (float)bbDesc.Height, 0, 1 };
    ctx->RSSetViewports(1, &vp);
    ctx->OMSetRenderTargets(1, &rtv, nullptr);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    ctx->VSSetShader(vs, nullptr, 0);
    ctx->PSSetShader(ps, nullptr, 0);
    ctx->VSSetConstantBuffers(0, 1, &cb);
    ctx->PSSetSamplers(0, 1, &smp);

    auto drawQuad = [&](float x0, float y0, float x1, float y1, ID3D11ShaderResourceView *srv) {
        D3D11_MAPPED_SUBRESOURCE ms = {};
        if (SUCCEEDED(ctx->Map(cb, 0, D3D11_MAP_WRITE_DISCARD, 0, &ms))) {
            float v[4] = { x0, y0, x1, y1 };
            memcpy(ms.pData, v, sizeof(v));
            ctx->Unmap(cb, 0);
        }
        ctx->PSSetShaderResources(0, 1, &srv);
        ctx->Draw(4, 0);
    };

    // Warmup so gplasync finishes compiling and linking the graphics pipeline library
    const float clearBlue[4] = { 0.0f, 0.0f, 0.5f, 1.0f };
    for (int f = 0; f < 15; f++) {
        ctx->ClearRenderTargetView(rtv, clearBlue);
        drawQuad(-1.0f, -1.0f, -0.333f, 1.0f, srvCtrl);
        drawQuad(-0.333f, -1.0f,  0.333f, 1.0f, srvBc1);
        drawQuad( 0.333f, -1.0f,  1.0f,   1.0f, srvBc7);
        sc->Present(0, 0);
        Sleep(5);
    }

    // Re-read backbuffer dimensions for deterministic readback
    D3D11_TEXTURE2D_DESC stDesc = {};
    backbuf->GetDesc(&stDesc);
    vp = { 0, 0, (float)stDesc.Width, (float)stDesc.Height, 0, 1 };
    ctx->RSSetViewports(1, &vp);
    ctx->OMSetRenderTargets(1, &rtv, nullptr);

    ctx->ClearRenderTargetView(rtv, clearBlue);
    drawQuad(-1.0f, -1.0f, -0.333f, 1.0f, srvCtrl);
    drawQuad(-0.333f, -1.0f,  0.333f, 1.0f, srvBc1);
    drawQuad( 0.333f, -1.0f,  1.0f,   1.0f, srvBc7);

    // Readback & verify CTRL (left = yellow), BC1 (middle = green), BC7 (right = red)
    stDesc.Usage = D3D11_USAGE_STAGING;
    stDesc.BindFlags = 0;
    stDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ID3D11Texture2D *staging = nullptr;
    hr = dev->CreateTexture2D(&stDesc, nullptr, &staging);
    if (FAILED(hr)) { printf("Create staging FAILED hr=0x%08lX\n", (unsigned long)hr); return 6; }
    ctx->CopyResource(staging, backbuf);

    D3D11_MAPPED_SUBRESOURCE map = {};
    hr = ctx->Map(staging, 0, D3D11_MAP_READ, 0, &map);
    int ctrlOk = 0, bc1Ok = 0, bc7Ok = 0;
    printf("BACKBUF=%ux%u\n", stDesc.Width, stDesc.Height);
    if (SUCCEEDED(hr)) {
        UINT y = stDesc.Height / 2;
        UINT xCtrl = stDesc.Width / 6;
        UINT xBc1  = stDesc.Width / 2;
        UINT xBc7  = (stDesc.Width * 5) / 6;
        const uint8_t *row   = (const uint8_t *)map.pData + y * map.RowPitch;
        const uint8_t *pCtrl = row + xCtrl * 4; // BGRA
        const uint8_t *pBc1  = row + xBc1 * 4;  // BGRA
        const uint8_t *pBc7  = row + xBc7 * 4;  // BGRA
        printf("PIXEL_CTRL(RGBA) RGBA=(%u,%u,%u,%u)\n", pCtrl[2], pCtrl[1], pCtrl[0], pCtrl[3]);
        printf("PIXEL_BC1(BC1)   RGBA=(%u,%u,%u,%u)\n", pBc1[2],  pBc1[1],  pBc1[0],  pBc1[3]);
        printf("PIXEL_BC7(BC7)   RGBA=(%u,%u,%u,%u)\n", pBc7[2],  pBc7[1],  pBc7[0],  pBc7[3]);
        ctrlOk = (pCtrl[2] >= 240 && pCtrl[1] >= 240 && pCtrl[0] <= 15);
        bc1Ok  = (pBc1[1]  >= 200 && pBc1[2]  <= 30  && pBc1[0]  <= 30);
        bc7Ok  = (pBc7[2]  >= 200 && pBc7[1]  <= 30  && pBc7[0]  <= 30);
        ctx->Unmap(staging, 0);
    } else {
        printf("Map staging FAILED hr=0x%08lX\n", (unsigned long)hr);
    }
    staging->Release();
    printf("CTRL_OK=%d BC1_OK=%d BC7_OK=%d\n", ctrlOk, bc1Ok, bc7Ok);

    // 200 animated frames FPS benchmark
    const int FRAMES = 200;
    double t0 = NowMs();
    for (int f = 0; f < FRAMES; f++) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        float s = 0.08f * sinf((float)f * 0.1f);
        float c[4] = { 0.05f, 0.05f, 0.15f + 0.1f * fabsf(sinf((float)f * 0.05f)), 1.0f };
        ctx->ClearRenderTargetView(rtv, c);
        drawQuad(-0.9f + s, -0.8f, -0.05f + s, 0.8f, srvBc1);
        drawQuad( 0.05f - s, -0.8f, 0.9f - s, 0.8f, srvBc7);
        hr = sc->Present(0, 0);
        if (FAILED(hr)) {
            printf("Present FAILED at frame %d hr=0x%08lX\n", f, (unsigned long)hr);
            break;
        }
    }
    double dt = NowMs() - t0;
    printf("BENCH: res=%ux%u frames=%d elapsed=%.2fms fps=%.2f ms_per_frame=%.3f\n",
           stDesc.Width, stDesc.Height, FRAMES, dt, (double)FRAMES * 1000.0 / dt, dt / (double)FRAMES);

    rs->Release();
    srvCtrl->Release(); srvBc1->Release(); srvBc7->Release();
    smp->Release(); cb->Release();
    vs->Release(); ps->Release();
    rtv->Release(); backbuf->Release();
    sc->Release(); ctx->Release(); dev->Release();
    DestroyWindow(hwnd);
    return (ctrlOk && bc1Ok && bc7Ok) ? 0 : 10;
}
