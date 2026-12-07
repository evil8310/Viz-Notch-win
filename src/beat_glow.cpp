#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "beat_glow.hpp"
#include <d3dcompiler.h>
#include <algorithm>
#include <cmath>
#include <string>

using Microsoft::WRL::ComPtr;

namespace {
    constexpr wchar_t kBeatGlowClassName[] = L"VizNotchBeatGlowClass";

    const char* kBeatGlowHlsl = R"(
cbuffer BeatGlowCB : register(b0) {
    float4 uResTimeStyle;  // xy=res, z=time, w=styleId
    float4 uNotchRect;     // x=cx, y=halfW, z=botY, w=traceNotch(0/1)
    float4 uNotchRadii;    // x=earR, y=botR, z=thicknessPx, w=opacity
    float4 uAudio;         // x=runnerPos, y=energy, z=bass, w=beatPunch
    float4 uColA;          // rgb, w=reactScale
    float4 uColB;          // rgb, w=beatWave
    float4 uColC;          // rgb, w=unused
};

struct VSOut {
    float4 pos : SV_Position;
};

VSOut VS_Main(uint vid : SV_VertexID) {
    VSOut o;
    float2 uv = float2((vid << 1) & 2, vid & 2);
    o.pos = float4(uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    return o;
}

float smin(float a, float b, float k) {
    float kk = max(k, 0.001);
    float h = max(kk - abs(a - b), 0.0) / kk;
    return min(a, b) - h * h * kk * 0.25;
}

float3 hsv2rgb(float h, float s, float v) {
    float3 p = abs(frac(h.xxx + float3(1.0, 2.0 / 3.0, 1.0 / 3.0)) * 6.0 - 3.0);
    return v * lerp(float3(1.0, 1.0, 1.0), saturate(p - 1.0), s);
}

float beamMask(float u, float head, float tailLen) {
    float behind = frac(head - u + 1.0);
    float ahead  = frac(u - head + 1.0);
    float nose   = smoothstep(0.032, 0.0, ahead);
    float tail   = pow(saturate(1.0 - behind / max(0.03, tailLen)), 1.85) * step(behind, tailLen);
    return max(nose, tail);
}

// Uniform physical arc-length perimeter coordinate u in [0, 1) clockwise from top-left
float perimeterU(float2 frag, float2 res, float dL, float dR, float dTop, float dB) {
    float perim = max(1.0, 2.0 * (res.x + res.y));
    float dMin = min(min(dL, dR), min(dTop, dB));
    if (dTop <= dMin + 0.001) return saturate(frag.x / res.x) * (res.x / perim);
    if (dR   <= dMin + 0.001) return (res.x + saturate(frag.y / res.y) * res.y) / perim;
    if (dB   <= dMin + 0.001) return (res.x + res.y + (res.x - clamp(frag.x, 0.0, res.x))) / perim;
    return (2.0 * res.x + res.y + (res.y - clamp(frag.y, 0.0, res.y))) / perim;
}

float4 PS_Main(VSOut inp) : SV_Target {
    float2 frag = inp.pos.xy;
    float2 res  = max(uResTimeStyle.xy, float2(1.0, 1.0));
    float t     = uResTimeStyle.z;
    int style   = (int)(uResTimeStyle.w + 0.5);

    float dL = frag.x;
    float dR = res.x - frag.x;
    float dB = res.y - frag.y;
    float dTop = frag.y;

    if (uNotchRect.w > 0.5) {
        float cx    = uNotchRect.x;
        float halfW = max(16.0, uNotchRect.y);
        float botY  = max(4.0,  uNotchRect.z);
        float er    = clamp(uNotchRadii.x, 2.0, 24.0);
        float br    = clamp(uNotchRadii.y, 2.0, min(halfW * 0.9, botY));

        float2 pN = float2(abs(frag.x - cx) - (halfW - br), frag.y - (botY - br));
        float dNotchBox = length(max(pN, 0.0)) + min(max(pN.x, pN.y), 0.0) - br;

        dTop = smin(dTop, dNotchBox, er * 1.45);
    }

    float d = min(min(dL, dR), min(dB, dTop));

    float insideMask = smoothstep(-0.75, 0.75, d);
    if (insideMask <= 0.001) return float4(0.0, 0.0, 0.0, 0.0);

    float dist  = max(0.0, d);
    float thick = max(2.0, uNotchRadii.z);

    if (dist > thick * 6.5) return float4(0.0, 0.0, 0.0, 0.0);

    float u = perimeterU(frag, res, dL, dR, dTop, dB);

    float head     = uAudio.x;
    float energy   = uAudio.y;
    float bass     = uAudio.z;
    float beat     = uAudio.w;
    float react    = uColA.w;
    float beatWave = uColB.w;

    // Wide dynamic range: calm & restrained between beats, vivid surge on every hit
    float beatDrive = saturate(0.18 + (0.28 * energy + 0.34 * bass + 0.62 * beat) * react);

    float3 col = uColA.rgb;
    float intensity = beatDrive;
    float localThick = thick;

    if (style == 1) {
        // Ambient Pulse: breathes deeply with bass + radiating edge ripple on beat hits
        float wave = 0.5 + 0.5 * sin(u * 12.56637 - beatWave * 6.2831853);
        float colorMix = saturate(0.25 + 0.45 * bass + 0.35 * beat + 0.15 * sin(t * 0.7));
        col = lerp(uColA.rgb, uColB.rgb, colorMix);
        intensity = saturate(0.16 + (0.26 * energy + 0.38 * bass + 0.68 * beat * (0.72 + 0.28 * wave)) * react);
        localThick = thick * (0.85 + 0.30 * beat * wave);
    } else if (style == 2) {
        // Neon Runner: fluid beam that extends, brightens & echoes around the edge on beats
        float tailLen = 0.17 + 0.14 * bass + 0.10 * beat;
        float m = beamMask(u, head, tailLen);
        float behind = frac(head - u + 1.0);
        col = lerp(uColA.rgb, uColB.rgb, saturate(behind / max(0.04, tailLen)));
        col = lerp(col, uColC.rgb, saturate(beat * 0.45));

        float beamInt = m * saturate(0.32 + (0.30 * energy + 0.32 * bass + 0.62 * beat) * react);
        float beatEcho = beat * 0.28 * react;
        intensity = max(beamInt, beatEcho);
        localThick = thick * (0.80 + 0.38 * m * beat);
    } else if (style == 3) {
        // Liquid Flow: multi-color traveling wave whose crests swell and brighten on beats
        float w1 = 0.5 + 0.5 * sin((u - head) * 6.2831853 * 2.0);
        float w2 = 0.5 + 0.5 * cos((u + head * 0.65) * 6.2831853);
        col = lerp(lerp(uColA.rgb, uColB.rgb, w1), uColC.rgb, saturate(w2 * 0.45 + beat * 0.35));
        float crest = lerp(0.55, 1.0, w1);
        intensity = crest * beatDrive;
        localThick = thick * (0.75 + 0.45 * w1 * (0.4 + 0.6 * beat));
    } else if (style == 4) {
        // Dual Comet: two opposing comets surging in tail length & head flare on beats
        float tailLen = 0.15 + 0.13 * bass + 0.09 * beat;
        float m1 = beamMask(u, head, tailLen);
        float m2 = beamMask(u, frac(head + 0.5), tailLen);
        float3 c1 = lerp(uColA.rgb, uColB.rgb, saturate(frac(head - u + 1.0) / max(0.04, tailLen)));
        float3 c2 = lerp(uColB.rgb, uColA.rgb, saturate(frac(head + 0.5 - u + 1.0) / max(0.04, tailLen)));
        float sum = max(m1 + m2, 0.0001);
        col = (c1 * m1 + c2 * m2) / sum;

        float mMax = max(m1, m2);
        float cometInt = mMax * saturate(0.32 + (0.30 * energy + 0.32 * bass + 0.65 * beat) * react);
        float beatEcho = beat * 0.24 * react;
        intensity = max(cometInt, beatEcho);
        localThick = thick * (0.80 + 0.40 * mMax * beat);
    } else {
        // Prism Wave: rainbow spectrum that surges in brightness and bloom on beats
        col = hsv2rgb(frac(u - head), saturate(0.92 - 0.18 * beat), 1.0);
        float shimmer = 0.80 + 0.20 * sin((u + beatWave) * 18.84955);
        intensity = beatDrive * shimmer;
        localThick = thick * (0.82 + 0.35 * beat);
    }

    if (intensity <= 0.002) return float4(0.0, 0.0, 0.0, 0.0);

    // Normalized exponential falloff so beats visibly push bloom inward without early saturation
    float core = exp(-dist / max(1.0, localThick * 0.22));
    float mid  = exp(-dist / max(1.8, localThick * 0.78));
    float halo = exp(-dist / max(3.5, localThick * 2.10));

    float profile = saturate(halo * 0.24 + mid * 0.38 + core * 0.44);
    float alpha = saturate(profile * intensity * insideMask * uNotchRadii.w);

    // Crisp white-hot core highlight triggered by beats
    float coreFlash = saturate(core * (0.16 + 0.58 * beat) * intensity);
    float3 rgb = lerp(col, float3(1.0, 1.0, 1.0), coreFlash);
    return float4(rgb * alpha, alpha);
}
)";

    LRESULT CALLBACK beatGlowWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
        if (msg == WM_NCHITTEST) return HTTRANSPARENT;
        if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
        if (msg == WM_SYSCOMMAND && (wParam & 0xFFF0) == SC_MINIMIZE) return 0;
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }

    float expSmooth(float cur, float tgt, float rate, float dt) {
        float k = 1.0f - std::exp(-rate * std::clamp(dt, 0.0005f, 0.05f));
        return cur + (tgt - cur) * k;
    }

    double wrap01(double v) {
        v = std::fmod(v, 1.0);
        return (v < 0.0) ? (v + 1.0) : v;
    }

    D2D1_COLOR_F hsvToRgb(float h, float s, float v) {
        h = static_cast<float>(wrap01(h));
        float c = v * s;
        float x = c * (1.0f - std::fabs(std::fmod(h * 6.0f, 2.0f) - 1.0f));
        float m = v - c;
        float r = 0.0f, g = 0.0f, b = 0.0f;

        int seg = static_cast<int>(h * 6.0f) % 6;
        switch (seg) {
        case 0: r = c; g = x; b = 0; break;
        case 1: r = x; g = c; b = 0; break;
        case 2: r = 0; g = c; b = x; break;
        case 3: r = 0; g = x; b = c; break;
        case 4: r = x; g = 0; b = c; break;
        default: r = c; g = 0; b = x; break;
        }
        return D2D1::ColorF(r + m, g + m, b + m, 1.0f);
    }

    D2D1_COLOR_F lerpColor(D2D1_COLOR_F a, D2D1_COLOR_F b, float t) {
        t = std::clamp(t, 0.0f, 1.0f);
        return D2D1::ColorF(
            a.r + (b.r - a.r) * t,
            a.g + (b.g - a.g) * t,
            a.b + (b.b - a.b) * t,
            1.0f);
    }
}

bool BeatGlowOverlay::initialize(HINSTANCE hInstance, const RECT& monitorRect) {
    if (!hInstance) hInstance = GetModuleHandleW(nullptr);

    WNDCLASSEXW existing = {};
    if (!GetClassInfoExW(hInstance, kBeatGlowClassName, &existing)) {
        WNDCLASSEXW wc = {};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = beatGlowWndProc;
        wc.hInstance = hInstance;
        wc.lpszClassName = kBeatGlowClassName;
        RegisterClassExW(&wc);
    }

    int w = std::max(1, static_cast<int>(monitorRect.right - monitorRect.left));
    int h = std::max(1, static_cast<int>(monitorRect.bottom - monitorRect.top));

    DWORD exStyle = WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOREDIRECTIONBITMAP |
                    WS_EX_NOACTIVATE | WS_EX_LAYERED | WS_EX_TRANSPARENT;

    m_hwnd = CreateWindowExW(
        exStyle, kBeatGlowClassName, L"Viz-Notch Beat Glow", WS_POPUP,
        monitorRect.left, monitorRect.top, w, h,
        nullptr, nullptr, hInstance, nullptr);
    if (!m_hwnd) return false;

    if (!createDeviceResources()) return false;
    if (!createShaders()) return false;
    if (!createSwapChain(static_cast<UINT>(w), static_cast<UINT>(h))) return false;

    m_width = static_cast<UINT>(w);
    m_height = static_cast<UINT>(h);
    m_visible = false;
    return true;
}

bool BeatGlowOverlay::createDeviceResources() {
    UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
    D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0 };

    if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags,
                                 levels, ARRAYSIZE(levels), D3D11_SDK_VERSION,
                                 &m_d3dDevice, nullptr, &m_d3dContext))) {
        return false;
    }

    return SUCCEEDED(m_d3dDevice.As(&m_dxgiDevice));
}

bool BeatGlowOverlay::createShaders() {
    if (!m_d3dDevice) return false;
    const std::string src(kBeatGlowHlsl);

    auto compile = [&](const char* entry, const char* profile, ComPtr<ID3DBlob>& out) -> bool {
        ComPtr<ID3DBlob> err;
        HRESULT hr = D3DCompile(src.data(), src.size(), nullptr, nullptr, nullptr,
                                entry, profile, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &out, &err);
        return SUCCEEDED(hr) && out;
    };

    ComPtr<ID3DBlob> vsBlob, psBlob;
    if (!compile("VS_Main", "vs_5_0", vsBlob)) return false;
    if (!compile("PS_Main", "ps_5_0", psBlob)) return false;

    if (FAILED(m_d3dDevice->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(),
                                               nullptr, &m_vs))) return false;
    if (FAILED(m_d3dDevice->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(),
                                              nullptr, &m_ps))) return false;

    D3D11_BUFFER_DESC cbd = {};
    cbd.ByteWidth = sizeof(BeatGlowCB);
    cbd.Usage = D3D11_USAGE_DYNAMIC;
    cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    return SUCCEEDED(m_d3dDevice->CreateBuffer(&cbd, nullptr, &m_cb));
}

bool BeatGlowOverlay::createSwapChain(UINT width, UINT height) {
    ComPtr<IDXGIAdapter> adapter;
    ComPtr<IDXGIFactory2> factory;
    if (FAILED(m_dxgiDevice->GetAdapter(&adapter))) return false;
    if (FAILED(adapter->GetParent(IID_PPV_ARGS(&factory)))) return false;

    DXGI_SWAP_CHAIN_DESC1 desc = {};
    desc.Width = width;
    desc.Height = height;
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.BufferCount = 2;
    desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    desc.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;

    if (FAILED(factory->CreateSwapChainForComposition(m_dxgiDevice.Get(), &desc, nullptr, &m_swapChain))) {
        return false;
    }

    ComPtr<ID3D11Texture2D> backTex;
    if (FAILED(m_swapChain->GetBuffer(0, IID_PPV_ARGS(&backTex)))) return false;
    if (FAILED(m_d3dDevice->CreateRenderTargetView(backTex.Get(), nullptr, &m_rtv))) return false;

    if (FAILED(DCompositionCreateDevice(m_dxgiDevice.Get(), IID_PPV_ARGS(&m_dcompDevice)))) return false;
    if (FAILED(m_dcompDevice->CreateTargetForHwnd(m_hwnd, TRUE, &m_dcompTarget))) return false;
    if (FAILED(m_dcompDevice->CreateVisual(&m_dcompVisual))) return false;

    m_dcompVisual->SetContent(m_swapChain.Get());
    m_dcompTarget->SetRoot(m_dcompVisual.Get());
    m_dcompDevice->Commit();
    return true;
}

bool BeatGlowOverlay::resizeSwapChain(UINT width, UINT height) {
    if (!m_swapChain || !m_d3dDevice) return false;

    if (m_d3dContext) {
        ID3D11RenderTargetView* nullRtv = nullptr;
        m_d3dContext->OMSetRenderTargets(1, &nullRtv, nullptr);
    }
    m_rtv.Reset();

    if (FAILED(m_swapChain->ResizeBuffers(2, width, height, DXGI_FORMAT_B8G8R8A8_UNORM, 0))) {
        return false;
    }

    ComPtr<ID3D11Texture2D> backTex;
    if (FAILED(m_swapChain->GetBuffer(0, IID_PPV_ARGS(&backTex)))) return false;
    if (FAILED(m_d3dDevice->CreateRenderTargetView(backTex.Get(), nullptr, &m_rtv))) return false;

    m_width = width;
    m_height = height;
    return true;
}

void BeatGlowOverlay::setMonitorRect(const RECT& monitorRect) {
    if (!m_hwnd) return;
    int w = std::max(1, static_cast<int>(monitorRect.right - monitorRect.left));
    int h = std::max(1, static_cast<int>(monitorRect.bottom - monitorRect.top));

    SetWindowPos(m_hwnd, HWND_TOPMOST,
                 monitorRect.left, monitorRect.top, w, h,
                 SWP_NOACTIVATE);

    if (static_cast<UINT>(w) != m_width || static_cast<UINT>(h) != m_height) {
        resizeSwapChain(static_cast<UINT>(w), static_cast<UINT>(h));
    }
}

void BeatGlowOverlay::resolveColors(const BeatGlowRenderParams& p,
                                    D2D1_COLOR_F& outA, D2D1_COLOR_F& outB, D2D1_COLOR_F& outC,
                                    float phase) const {
    D2D1_COLOR_F base;
    switch (p.colorTheme) {
    case 1: // Cyber Neon
        base = D2D1::ColorF(0.04f, 0.90f, 1.00f, 1.0f);
        break;
    case 2: // Sunset
        base = D2D1::ColorF(1.00f, 0.38f, 0.18f, 1.0f);
        break;
    case 3: // Emerald
        base = D2D1::ColorF(0.14f, 0.94f, 0.56f, 1.0f);
        break;
    case 4: // Rainbow
        base = hsvToRgb(phase, 0.90f, 1.0f);
        break;
    default: // Album Art / Default Accent
        base = p.hasMedia
            ? p.albumAccent
            : D2D1::ColorF(0.18f, 0.80f, 1.00f, 1.0f);
        break;
    }

    outA = base;
    outB = base;
    outC = base;
}

void BeatGlowOverlay::render(const BeatGlowRenderParams& p) {
    if (!m_hwnd || !m_d3dContext || !m_rtv || !m_vs || !m_ps || !m_cb || !m_swapChain) return;

    const float dt = std::clamp(p.dt, 0.0005f, 0.05f);
    const float react = std::clamp(p.reactivity, 0.35f, 1.75f);
    const bool activeStyle = (!p.forceHide && p.style != BeatGlowStyle::Off);

    float rawBass   = activeStyle ? std::max(0.0f, p.bass)   : 0.0f;
    float rawEnergy = activeStyle ? std::max(0.0f, p.energy) : 0.0f;
    float rawBeat   = activeStyle ? std::max(0.0f, p.beat)   : 0.0f;
    bool hasAudio   = (rawBass > 0.0008f || rawEnergy > 0.0008f);

    // Track independent rolling baselines & peaks so quiet and loud tracks react equally well
    if (hasAudio) {
        m_bassAvg    = expSmooth(m_bassAvg,    rawBass,   1.6f, dt);
        m_energyAvg  = expSmooth(m_energyAvg,  rawEnergy, 1.6f, dt);
        m_bassPeak   = (rawBass   > m_bassPeak)   ? expSmooth(m_bassPeak,   rawBass,   18.0f, dt)
                                                  : std::max(0.012f, expSmooth(m_bassPeak,   rawBass,   0.45f, dt));
        m_energyPeak = (rawEnergy > m_energyPeak) ? expSmooth(m_energyPeak, rawEnergy, 18.0f, dt)
                                                  : std::max(0.012f, expSmooth(m_energyPeak, rawEnergy, 0.45f, dt));
    }

    float normBass   = hasAudio ? std::clamp(rawBass   / std::max(0.008f, m_bassPeak),   0.0f, 1.25f) : 0.0f;
    float normEnergy = hasAudio ? std::clamp(rawEnergy / std::max(0.008f, m_energyPeak), 0.0f, 1.25f) : 0.0f;

    // Fast attack on bass/energy hits, smooth organic release
    m_bassSmooth   = expSmooth(m_bassSmooth,   normBass,   (normBass   > m_bassSmooth)   ? 26.0f : 6.0f, dt);
    m_energySmooth = expSmooth(m_energySmooth, normEnergy, (normEnergy > m_energySmooth) ? 20.0f : 5.2f, dt);

    // Flux-based beat trigger combined with BeatDetector's beat signal
    m_beatCooldown = std::max(0.0f, m_beatCooldown - dt);
    float bassRatio   = hasAudio ? (rawBass   / std::max(0.004f, m_bassAvg))   : 0.0f;
    float energyRatio = hasAudio ? (rawEnergy / std::max(0.004f, m_energyAvg)) : 0.0f;
    float bassJump    = rawBass - m_prevBass;
    m_prevBass        = rawBass;

    bool fluxHit = hasAudio &&
                   ((bassRatio > 1.26f && bassJump > 0.0f) || energyRatio > 1.32f || rawBeat > 0.20f);

    if (activeStyle && fluxHit && m_beatCooldown <= 0.0f) {
        float hitStrength = std::clamp(std::max({ rawBeat, (bassRatio - 1.0f) * 1.4f, (energyRatio - 1.0f) * 1.2f }), 0.65f, 1.0f);
        m_beatPunch = std::max(m_beatPunch, hitStrength);
        m_beatCooldown = 0.13f; // ~130 ms cooldown prevents double-triggers while tracking up to ~460 BPM
    } else {
        m_beatPunch = expSmooth(m_beatPunch, 0.0f, 6.2f, dt);
    }

    m_beatWave = static_cast<float>(wrap01(static_cast<double>(m_beatWave) + static_cast<double>(dt) * (0.35 + 1.4 * m_beatPunch)));

    float targetVis = activeStyle ? 1.0f : 0.0f;
    m_visAlpha = expSmooth(m_visAlpha, targetVis, activeStyle ? 8.5f : 6.5f, dt);

    if (m_visAlpha < 0.005f) {
        m_visAlpha = 0.0f;
        if (m_visible) {
            ShowWindow(m_hwnd, SW_HIDE);
            m_visible = false;
        }
        return;
    }

    if (!m_visible) {
        ShowWindow(m_hwnd, SW_SHOWNOACTIVATE);
        m_visible = true;
    }

    if (p.notchHwnd && IsWindow(p.notchHwnd)) {
        if (GetWindow(m_hwnd, GW_HWNDPREV) != p.notchHwnd) {
            SetWindowPos(m_hwnd, p.notchHwnd, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        }
    }

    // Smooth inertia velocity that visibly surges on every beat
    float targetVel = 0.045f + (0.10f * m_energySmooth + 0.14f * m_bassSmooth + 0.34f * m_beatPunch) * react;
    m_runnerVel = expSmooth(m_runnerVel, targetVel, (targetVel > m_runnerVel) ? 14.0f : 4.2f, dt);
    m_runnerPos = wrap01(m_runnerPos + static_cast<double>(m_runnerVel) * static_cast<double>(dt));

    D2D1_COLOR_F colA, colB, colC;
    resolveColors(p, colA, colB, colC, p.animTime * 0.10f);

    const bool traceNotch = p.outlineNotch && p.notch.visible && (p.notch.offsetY + p.notch.height > 4.0f);

    // Distinct thickness breathing between quiet passages (0.45x) and beat peaks (~1.45x)
    float thickScale = 0.45f + (0.32f * m_bassSmooth + 0.65f * m_beatPunch) * react;
    float targetThick = std::clamp(p.thicknessPx * thickScale, 2.0f, 44.0f);
    m_thickSmooth = expSmooth(m_thickSmooth, targetThick, (targetThick > m_thickSmooth) ? 24.0f : 6.5f, dt);

    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (SUCCEEDED(m_d3dContext->Map(m_cb.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        auto* cb = reinterpret_cast<BeatGlowCB*>(mapped.pData);
        cb->resX        = static_cast<float>(m_width);
        cb->resY        = static_cast<float>(m_height);
        cb->time        = p.animTime;
        cb->styleId     = static_cast<float>(static_cast<int>(p.style));

        cb->notchCx     = p.notch.centerX;
        cb->notchHalfW  = std::max(16.0f, p.notch.width * 0.5f);
        cb->notchBotY   = std::max(4.0f, p.notch.offsetY + p.notch.height);
        cb->traceNotch  = traceNotch ? 1.0f : 0.0f;

        cb->earR        = p.notch.earRadius;
        cb->botR        = p.notch.bottomRadius;
        cb->thicknessPx = m_thickSmooth;
        cb->opacity     = std::clamp(p.opacity * m_visAlpha, 0.0f, 1.0f);

        cb->runnerPos   = static_cast<float>(m_runnerPos);
        cb->energy      = m_energySmooth;
        cb->bass        = m_bassSmooth;
        cb->beat        = m_beatPunch;

        cb->colAR = colA.r; cb->colAG = colA.g; cb->colAB = colA.b; cb->reactScale = react;
        cb->colBR = colB.r; cb->colBG = colB.g; cb->colBB = colB.b; cb->beatWave   = m_beatWave;
        cb->colCR = colC.r; cb->colCG = colC.g; cb->colCB = colC.b; cb->padC       = 1.0f;
        m_d3dContext->Unmap(m_cb.Get(), 0);
    }

    const float clearCol[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    ID3D11RenderTargetView* rtv = m_rtv.Get();
    m_d3dContext->OMSetRenderTargets(1, &rtv, nullptr);
    m_d3dContext->ClearRenderTargetView(rtv, clearCol);

    D3D11_VIEWPORT vp = { 0.0f, 0.0f, static_cast<float>(m_width), static_cast<float>(m_height), 0.0f, 1.0f };
    m_d3dContext->RSSetViewports(1, &vp);
    m_d3dContext->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
    m_d3dContext->IASetInputLayout(nullptr);
    m_d3dContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

    m_d3dContext->VSSetShader(m_vs.Get(), nullptr, 0);
    m_d3dContext->PSSetShader(m_ps.Get(), nullptr, 0);
    ID3D11Buffer* cbs[1] = { m_cb.Get() };
    m_d3dContext->PSSetConstantBuffers(0, 1, cbs);

    m_d3dContext->Draw(3, 0);

    ID3D11RenderTargetView* nullRtv = nullptr;
    m_d3dContext->OMSetRenderTargets(1, &nullRtv, nullptr);

    m_swapChain->Present(0, 0);
}

void BeatGlowOverlay::shutdown() {
    if (m_hwnd) {
        DestroyWindow(m_hwnd);
        m_hwnd = nullptr;
    }
    m_dcompVisual.Reset();
    m_dcompTarget.Reset();
    m_dcompDevice.Reset();
    m_cb.Reset();
    m_ps.Reset();
    m_vs.Reset();
    m_rtv.Reset();
    m_swapChain.Reset();
    m_dxgiDevice.Reset();
    m_d3dContext.Reset();
    m_d3dDevice.Reset();
    m_visible = false;
}