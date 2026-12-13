#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "desktop_layer.hpp"
#include <d3dcompiler.h>
#include <windowsx.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cwchar>
#include <string>

using Microsoft::WRL::ComPtr;

namespace {
    constexpr wchar_t kDesktopLayerClassName[] = L"VizNotchDesktopLayerClass";

    const char* kCommonHlsl = R"(
cbuffer CosmicCB : register(b0) {
    float4 uResTimeScale;   // xy=res, z=time, w=scalePx
    float4 uCenterOpBg;     // xy=centerPx, z=opacity, w=backdrop(0/1)
    float4 uAudio;          // x=bass, y=energy, z=beat, w=songProg
    float4 uC1;             // rgb=primary, w=details(0/1)
    float4 uC2;             // rgb=secondary, w=showStars(0/1)
    float4 uC3;             // rgb=tertiary, w=playing(0/1)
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

float hash21(float2 p) {
    p = frac(p * float2(234.34, 435.345));
    p += dot(p, p + 34.23);
    return frac(p.x * p.y);
}

float vnoise(float2 p) {
    float2 i = floor(p);
    float2 f = frac(p);
    f = f * f * (3.0 - 2.0 * f);
    float a = hash21(i);
    float b = hash21(i + float2(1.0, 0.0));
    float c = hash21(i + float2(0.0, 1.0));
    float d = hash21(i + float2(1.0, 1.0));
    return lerp(lerp(a, b, f.x), lerp(c, d, f.x), f.y);
}

float fbm(float2 p) {
    float v = 0.0;
    float a = 0.5;
    float2x2 rot = float2x2(0.80, -0.60, 0.60, 0.80);
    for (int i = 0; i < 5; ++i) {
        v += a * vnoise(p);
        p = mul(rot, p) * 2.04 + float2(13.7, 9.2);
        a *= 0.5;
    }
    return v;
}

float3 aces(float3 x) {
    return saturate((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14));
}

float3 starLayer(float2 uv, float scale, float time, float seedOff) {
    float2 gv = frac(uv * scale) - 0.5;
    float2 id = floor(uv * scale);
    float h = hash21(id + seedOff);
    if (h < 0.82) return float3(0.0, 0.0, 0.0);
    float2 off = float2(hash21(id + 17.3 + seedOff), hash21(id + 41.9 + seedOff)) - 0.5;
    float d = length(gv - off * 0.72);
    float twinkle = 0.72 + 0.28 * sin(time * (1.2 + h * 3.0) + h * 50.0);
    float core = smoothstep(0.085, 0.008, d) * twinkle;
    float halo = exp(-d * 18.0) * 0.25 * twinkle;
    float3 tint = lerp(float3(0.75, 0.86, 1.0), float3(1.0, 0.84, 0.66), frac(h * 19.7));
    return tint * (core + halo) * ((h - 0.82) / 0.18);
}

float4 finalizeOutput(float3 col, float shapeMask) {
    col = aces(col);
    float lum = max(col.r, max(col.g, col.b));
    float a = (uCenterOpBg.w > 0.5)
        ? uCenterOpBg.z
        : saturate(max(shapeMask, lum * 1.45)) * uCenterOpBg.z;
    return float4(col * a, a);
}
)";

    const char* kEventHorizonHlsl = R"(
float2x2 rot2(float a) {
    float s = sin(a), c = cos(a);
    return float2x2(c, -s, s, c);
}

float4 PS_EventHorizon(VSOut inp) : SV_Target {
    float2 frag = inp.pos.xy;
    float R = max(60.0, 125.0 * uResTimeScale.w);
    float2 p = (frag - uCenterOpBg.xy) / R;
    float r = length(p);
    float t = uResTimeScale.z;

    float3 iceCol  = lerp(float3(0.58, 0.78, 1.00), uC2.rgb, 0.32);
    float3 goldCol = lerp(float3(0.95, 0.72, 0.44), uC1.rgb, 0.38);
    float3 deepCol = lerp(float3(0.09, 0.13, 0.24), uC3.rgb * 0.35, 0.45);

    float3 col = float3(0.0, 0.0, 0.0);

    if (uC2.w > 0.5) {
        float2 sp = mul(rot2(t * 0.004), p * 0.55);
        col += starLayer(sp, 14.0, t, 1.0) * 0.72;
        col += starLayer(sp * 1.15, 26.0, t, 7.0) * 0.48;
    }

    {
        float2 np1 = mul(rot2(t * 0.012), float2(p.x * 0.65 - p.y * 0.42, p.x * 0.42 + p.y * 0.65));
        float nCloud = fbm(np1 * 1.45 + float2(t * 0.012, -t * 0.009));
        float nFine  = fbm(np1 * 3.60 - float2(t * 0.016, t * 0.011));
        float radialEnv = smoothstep(0.95, 1.55, r) * exp(-max(0.0, r - 1.3) * 0.46);
        float upperPlume = smoothstep(0.15, 0.85, nCloud * 0.68 + nFine * 0.48) * radialEnv;
        float goldKnot = pow(saturate(nFine * nCloud * 1.70), 2.35) * radialEnv;

        col += deepCol * upperPlume * 0.85;
        col += goldCol * goldKnot * 1.38;
        col += iceCol * pow(saturate(nCloud * 0.95), 2.65) * radialEnv * 0.46;
    }

    if (r > 0.96) {
        float2 lp = float2(p.x * 0.82, p.y * 1.04);
        float lr = length(lp);

        float omegaInner = 0.68 / pow(max(0.85, lr), 1.5);
        float omegaOuter = 0.34 / pow(max(0.85, lr), 1.15);

        float2 rotInner = mul(rot2(-t * omegaInner), lp);
        float2 rotOuter = mul(rot2(-t * omegaOuter + 1.4), lp);

        float logR = log(max(lr, 0.001));
        float ringCoordA = (logR + t * 0.065) * 14.0;
        float ringCoordB = (logR + t * 0.038) * 22.0;

        float warp = fbm(rotInner * 2.4 + float2(t * 0.06, -t * 0.05));
        float angleA = atan2(rotInner.y, rotInner.x);
        float angleB = atan2(rotOuter.y, rotOuter.x);

        float2 uvA = float2(cos(angleA) * 1.6, sin(angleA) * 1.6) + float2(ringCoordA * 0.22, warp * 1.4);
        float2 uvB = float2(cos(angleB) * 2.4, sin(angleB) * 2.4) + float2(ringCoordB * 0.18, -warp * 1.2);

        float fiberA = 1.0 - abs(fbm(uvA) * 2.0 - 1.0);
        float fiberB = 1.0 - abs(fbm(uvB) * 2.0 - 1.0);
        float fineFibers = pow(saturate(0.55 * fiberA + 0.52 * fiberB), 1.95);
        float hotFilaments = pow(saturate(fiberA * fiberB * 1.75), 2.3);

        float lensEnv = exp(-max(0.0, lr - 0.95) * 1.34) * smoothstep(0.96, 1.05, r);
        float flankBoost = 1.0 + 0.56 * exp(-abs(p.y) * 2.15) * exp(-max(0.0, abs(p.x) - 1.0) * 0.54);

        float3 arcCol = lerp(iceCol * 1.35, goldCol * 1.12, smoothstep(1.06, 2.05, lr));
        col += arcCol * fineFibers * lensEnv * flankBoost * 1.55;
        col += lerp(float3(1.0, 0.97, 0.92), iceCol, 0.35) * hotFilaments * lensEnv * 1.10;

        float einstein = exp(-abs(r - 1.04) * 9.5) * 1.12;
        col += lerp(float3(0.95, 0.98, 1.0), iceCol, 0.45) * einstein;
    }

    {
        float yAbs = abs(p.y);
        float xOut = max(0.0, abs(p.x) - 0.98);
        float flareW = 0.017 + 0.155 * exp(-xOut * 2.75);
        float beamCore = exp(-yAbs / max(0.006, flareW * 0.32));
        float beamHalo = exp(-yAbs / max(0.025, flareW * 1.48));

        float stream1 = fbm(float2(p.x * 2.2 - t * 0.85, p.y * 8.5));
        float stream2 = fbm(float2(p.x * 4.5 - t * 1.45, p.y * 13.0 + stream1 * 1.4));
        float flowTex = 0.62 + 0.72 * pow(saturate(0.5 * stream1 + 0.6 * stream2), 1.35);
        float xFade = exp(-xOut * 0.38) * smoothstep(0.92, 1.04, abs(p.x));

        float3 sideTint = (p.x < 0.0) ? lerp(float3(1.0, 0.95, 0.86), goldCol, 0.45)
                                      : lerp(float3(0.94, 0.98, 1.0), iceCol, 0.40);
        col += sideTint * (beamCore * 2.25 + beamHalo * 0.66) * flowTex * xFade;
    }

    float insideVoid = smoothstep(1.005, 0.982, r);
    col *= (1.0 - insideVoid);

    if (uC1.w > 0.5) {
        float midFlow = 0.82 + 0.18 * sin(p.x * 7.0 - t * 1.8);
        float midLine = exp(-abs(p.y) * 95.0) * exp(-r * 0.85) * insideVoid * midFlow;
        float midHalo = exp(-abs(p.y) * 20.0) * exp(-r * 0.90) * insideVoid * 0.22;
        col += iceCol * (midLine * 0.78 + midHalo);
    }

    float ringAng = atan2(p.y, p.x);
    float photonEcho = 0.82 + 0.22 * sin(ringAng * 2.0 - t * 1.35) + 0.12 * sin(ringAng * 3.0 - t * 2.10);
    float photon = exp(-abs(r - 1.00) * 34.0);
    float photonOuter = exp(-abs(r - 1.03) * 14.0) * 0.55;
    col += lerp(float3(1.0, 0.99, 1.0), iceCol, 0.35) * (photon * 2.15 + photonOuter) * photonEcho;

    float mask = saturate(insideVoid + exp(-max(0.0, r - 1.0) * 0.85));
    return finalizeOutput(col, mask);
}
)";

    const char* kSolarEclipseHlsl = R"(
float4 PS_SolarEclipse(VSOut inp) : SV_Target {
    float2 frag = inp.pos.xy;
    float R = max(65.0, 145.0 * uResTimeScale.w);
    float2 p = (frag - uCenterOpBg.xy) / R;
    float r = length(p);
    float t = uResTimeScale.z * (uC3.w > 0.5 ? 1.0 : 0.45);
    float pulse = 1.0 + 0.16 * uAudio.x + 0.08 * uAudio.y;

    float3 hotWhite = float3(1.00, 0.97, 0.92);
    float3 fireCol  = lerp(float3(1.00, 0.44, 0.12), uC1.rgb, 0.30);
    float3 bloodCol = lerp(float3(0.58, 0.09, 0.03), uC3.rgb * 0.55, 0.28);

    float3 col = float3(0.0, 0.0, 0.0);

    float downBias = smoothstep(-0.32, 0.88, p.y / max(r, 0.001));

    {
        float2 sp = p * 1.35 + float2(0.0, -t * 0.12);
        float s1 = fbm(sp);
        float s2 = fbm(sp * 2.2 + float2(s1 * 1.4, -t * 0.18));
        float smokeEnv = exp(-max(0.0, r - 0.95) * 1.35) * smoothstep(-0.45, 0.55, p.y);
        float smoke = pow(saturate(s1 * 0.55 + s2 * 0.65), 1.45) * smokeEnv;
        col += bloodCol * smoke * 1.35 * pulse;
        col += fireCol * pow(smoke, 2.2) * 0.95 * pulse;
    }

    if (r > 0.94) {
        float rimDist = max(0.0, r - 1.0);
        float edgeWarp = (fbm(float2(atan2(p.y, p.x) * 5.0, t * 0.35)) - 0.5) * 0.065;
        float wDist = max(0.0, rimDist + edgeWarp * downBias);

        float whiteRim = exp(-wDist * 26.0) * pow(downBias, 1.45);
        float orangeRim = exp(-wDist * 8.5) * pow(downBias, 1.15);
        float faintTopRim = exp(-rimDist * 22.0) * 0.12;

        col += hotWhite * whiteRim * 2.6 * pulse;
        col += fireCol * orangeRim * 1.45 * pulse;
        col += bloodCol * exp(-wDist * 3.8) * downBias * 0.75;
        col += fireCol * faintTopRim;
    }

    if (p.y > 0.72) {
        float yDrop = max(0.0, p.y - 0.96);
        float dropFade = exp(-yDrop * 0.85) * smoothstep(0.75, 1.02, p.y);

        float nMain = fbm(float2(p.x * 4.0, p.y * 1.8 - t * 0.55));
        float mainX = p.x - (nMain - 0.5) * 0.11 * saturate(yDrop * 1.4);
        float mainWidth = lerp(0.11, 0.022, saturate(yDrop * 0.65));
        float mainCore = exp(-abs(mainX) / max(0.008, mainWidth * 0.45));
        float mainGlow = exp(-abs(mainX) / max(0.03, mainWidth * 1.8));
        col += hotWhite * mainCore * dropFade * 2.3 * pulse;
        col += fireCol * mainGlow * dropFade * 0.95 * pulse;

        if (uC1.w > 0.5) {
            float dripPos[4] = { -0.20, 0.18, -0.78, 0.76 };
            float dripLen[4] = {  1.35, 1.65,  2.10, 1.95 };
            for (int i = 0; i < 4; ++i) {
                float dx0 = p.x - dripPos[i];
                float dn = fbm(float2(p.x * 6.0 + i * 3.1, p.y * 2.4 - t * 0.65));
                float dx = dx0 - (dn - 0.5) * 0.08;
                float startY = sqrt(max(0.05, 1.0 - dripPos[i] * dripPos[i]));
                float localDrop = max(0.0, p.y - startY);
                float env = smoothstep(startY - 0.08, startY + 0.05, p.y) * exp(-localDrop * dripLen[i]);
                float w = lerp(0.042, 0.010, saturate(localDrop));
                float sCore = exp(-abs(dx) / max(0.005, w));
                col += lerp(hotWhite, fireCol, saturate(localDrop * 0.9)) * sCore * env * 1.45 * pulse;
            }
        }
    }

    if (uC2.w > 0.5 && r > 0.98 && r < 2.25) {
        float2 ep = p * 8.5 + float2(0.0, t * 0.35);
        float2 eid = floor(ep);
        float2 egv = frac(ep) - 0.5;
        float eh = hash21(eid + 11.7);
        if (eh > 0.87) {
            float2 eoff = float2(hash21(eid + 3.1), hash21(eid + 7.9)) - 0.5;
            float2 d = egv - eoff * 0.65;
            float spark = smoothstep(0.07, 0.01, length(float2(d.x * 2.8, d.y * 0.55)));
            float sMask = smoothstep(-0.25, 0.65, p.y) * exp(-max(0.0, r - 1.0) * 1.6);
            col += lerp(fireCol, hotWhite, 0.45) * spark * sMask * 1.6;
        }
    }

    float moonMask = smoothstep(1.006, 0.988, r);
    col *= (1.0 - moonMask);

    float shapeMask = saturate(moonMask + exp(-max(0.0, r - 1.0) * 1.15) * (0.4 + 0.6 * downBias));
    return finalizeOutput(col, shapeMask);
}
)";

    const char* kCelestialOrreryHlsl = R"(
float drawRing(float r, float targetR, float pxWidth) {
    return smoothstep(pxWidth, pxWidth * 0.2, abs(r - targetR));
}

float drawNodeGlow(float2 p, float2 c, float rad) {
    float d = length(p - c);
    return smoothstep(rad, rad * 0.15, d) + exp(-d / max(0.004, rad * 1.8)) * 0.55;
}

float4 PS_CelestialOrrery(VSOut inp) : SV_Target {
    float2 frag = inp.pos.xy;
    float R = max(70.0, 175.0 * uResTimeScale.w);
    float2 p = (frag - uCenterOpBg.xy) / R;
    float r = length(p);
    float px = 1.0 / R;
    float t = uResTimeScale.z * (uC3.w > 0.5 ? 1.0 : 0.35);
    float pulse = 1.0 + 0.14 * uAudio.x + 0.06 * uAudio.y;

    float3 goldCore = lerp(float3(1.00, 0.94, 0.78), uC2.rgb, 0.20);
    float3 goldMid  = lerp(float3(0.96, 0.68, 0.24), uC1.rgb, 0.28);
    float3 goldDeep = lerp(float3(0.58, 0.30, 0.06), uC3.rgb * 0.75, 0.25);

    float3 col = float3(0.0, 0.0, 0.0);

    if (r < 1.08) {
        float inSphere = smoothstep(1.004, 0.992, r);
        if (inSphere > 0.001) {
            float z = sqrt(max(0.0, 1.0 - r * r));
            float3 N = normalize(float3(p.x, p.y, z));
            float3 L = normalize(float3(-0.955, -0.06, -0.29));
            float ndl = dot(N, L);

            float2 surfUV = p * 4.2 + float2(t * 0.004, 0.0);
            float craters = fbm(surfUV * 2.2) * 0.65 + fbm(surfUV * 6.5) * 0.35;
            float relief = smoothstep(0.18, 0.82, craters);

            float lit = smoothstep(-0.08, 0.58, ndl + (relief - 0.5) * 0.16);
            float rimFresnel = pow(1.0 - z, 3.2) * smoothstep(-0.35, 0.45, -p.x);
            float3 surfaceCol = lerp(goldDeep, goldMid, relief) * lit * 1.45;
            surfaceCol += goldCore * rimFresnel * (0.75 + 0.55 * relief) * 1.55;
            col += surfaceCol * inSphere * pulse;
        }

        float leftBias = smoothstep(-0.15, 0.95, -p.x / max(r, 0.001));
        float limbHalo = exp(-abs(r - 1.0) * 18.0) * leftBias * 0.95 * pulse;
        float limbFine = drawRing(r, 1.0, px * 1.6) * (0.18 + 0.82 * leftBias);
        col += goldMid * limbHalo + goldCore * limbFine * 0.85;
    }

    {
        float vAxis = smoothstep(px * 1.4, px * 0.25, abs(p.x)) * smoothstep(2.45, 2.05, abs(p.y));
        float hAxis = smoothstep(px * 1.3, px * 0.25, abs(p.y)) * exp(-abs(p.x) * 1.45);
        col += goldMid * (vAxis * 0.52 + hAxis * 0.48);

        float r1 = drawRing(r, 0.34, px * 1.35);
        float r2 = drawRing(r, 0.56, px * 1.35);
        col += goldMid * (r1 * 0.55 + r2 * 0.42);

        if (uC1.w > 0.5) {
            float ang = atan2(p.y, p.x);
            float dots = smoothstep(0.35, 0.85, sin(ang * 130.0));
            float rOuter = drawRing(r, 1.18, px * 1.3) * dots * 0.34;
            col += goldMid * rOuter;
        }
    }

    {
        float coreGlow = exp(-r * 6.5) * 1.25 + exp(-r * 22.0) * 2.4;
        float spikeH = exp(-abs(p.y) * 52.0) * exp(-abs(p.x) * 3.8);
        float spikeV = exp(-abs(p.x) * 52.0) * exp(-abs(p.y) * 3.8);
        float diag1 = exp(-abs(p.x - p.y) * 65.0) * exp(-r * 9.5) * 0.35;
        float diag2 = exp(-abs(p.x + p.y) * 65.0) * exp(-r * 9.5) * 0.35;
        col += lerp(goldMid, goldCore, 0.65) * (coreGlow + (spikeH + spikeV) * 1.35 + diag1 + diag2) * pulse;
    }

    if (uC1.w > 0.5) {
        col += goldCore * drawNodeGlow(p, float2(0.0, -0.56), 0.022) * 0.95;
        col += goldCore * drawNodeGlow(p, float2(0.0,  0.56), 0.022) * 0.95;
        col += goldCore * drawNodeGlow(p, float2(-0.56, 0.0), 0.020) * 0.85;
        col += goldCore * drawNodeGlow(p, float2( 0.56, 0.0), 0.020) * 0.85;
        col += goldCore * drawNodeGlow(p, float2(0.0, -1.00), 0.026) * 1.15;
        col += goldCore * drawNodeGlow(p, float2(0.0,  1.00), 0.026) * 1.15;

        float orbAng = t * 0.45;
        col += goldCore * drawNodeGlow(p, float2(cos(orbAng), sin(orbAng)) * 0.34, 0.018) * 0.90;

        float2 topNode = float2(0.0, -1.46);
        col += goldCore * drawNodeGlow(p, topNode, 0.032) * 1.2;
        col += goldMid * drawRing(length(p - topNode), 0.135, px * 1.3) * 0.58;
        col += goldCore * drawNodeGlow(p, float2(0.0, -2.02), 0.030) * 1.25;

        float2 botOrb = float2(0.0, 1.38);
        float dBot = length(p - botOrb);
        col += goldCore * drawNodeGlow(p, botOrb, 0.044) * 1.45 * pulse;
        col += goldMid * drawRing(dBot, 0.165, px * 1.3) * 0.55;
        float cradle = drawRing(dBot, 0.25, px * 1.2) * smoothstep(0.04, 0.14, p.y - botOrb.y);
        col += goldMid * cradle * 0.38;

        float2 bot2 = float2(0.0, 1.76);
        col += goldCore * drawNodeGlow(p, bot2, 0.018) * 0.85;
        col += goldMid * drawRing(length(p - bot2), 0.072, px * 1.25) * 0.52;

        float2 cPos = float2(0.0, 2.06);
        float cOuter = smoothstep(0.068, 0.056, length(p - cPos));
        float cInner = smoothstep(0.062, 0.050, length(p - (cPos + float2(0.0, 0.022))));
        col += goldCore * saturate(cOuter - cInner) * 1.15;

        col += goldCore * drawNodeGlow(p, float2(0.0, 2.28), 0.032) * 1.35;
    }

    float mask = saturate(smoothstep(1.25, 0.85, r) + smoothstep(0.28, 0.0, abs(p.x)) * smoothstep(2.45, 2.0, abs(p.y)));
    return finalizeOutput(col, mask);
}
)";

    HWND findDesktopHost() {
        HWND progman = FindWindowW(L"Progman", nullptr);
        if (progman && FindWindowExW(progman, nullptr, L"SHELLDLL_DefView", nullptr)) {
            return progman;
        }
        HWND host = nullptr;
        EnumWindows([](HWND top, LPARAM lp) -> BOOL {
            if (FindWindowExW(top, nullptr, L"SHELLDLL_DefView", nullptr)) {
                *reinterpret_cast<HWND*>(lp) = top;
                return FALSE;
            }
            return TRUE;
        }, reinterpret_cast<LPARAM>(&host));
        return host ? host : progman;
    }

    bool isDesktopExposedAt(POINT pt, HWND selfHwnd) {
        HWND hit = WindowFromPoint(pt);
        if (!hit || hit == selfHwnd) return true;

        auto isShellClass = [](HWND h) -> bool {
            wchar_t cls[64] = {};
            if (GetClassNameW(h, cls, ARRAYSIZE(cls)) <= 0) return false;
            return std::wcscmp(cls, L"SysListView32") == 0 ||
                   std::wcscmp(cls, L"SHELLDLL_DefView") == 0 ||
                   std::wcscmp(cls, L"Progman") == 0 ||
                   std::wcscmp(cls, L"WorkerW") == 0;
        };

        if (isShellClass(hit)) return true;
        HWND root = GetAncestor(hit, GA_ROOT);
        if (root && root != hit && isShellClass(root)) return true;
        return false;
    }

    bool ptInRect(float x, float y, const D2D1_RECT_F& r) {
        return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom;
    }

    float expSmooth(float cur, float tgt, float rate, float dt) {
        float k = 1.0f - std::exp(-rate * std::clamp(dt, 0.0005f, 0.05f));
        return cur + (tgt - cur) * k;
    }

    D2D1_COLOR_F smoothColor(D2D1_COLOR_F cur, D2D1_COLOR_F tgt, float rate, float dt) {
        return D2D1::ColorF(
            expSmooth(cur.r, tgt.r, rate, dt),
            expSmooth(cur.g, tgt.g, rate, dt),
            expSmooth(cur.b, tgt.b, rate, dt),
            1.0f);
    }

    D2D1_COLOR_F complementOf(D2D1_COLOR_F c) {
        return D2D1::ColorF(
            std::clamp(1.0f - c.r * 0.65f + 0.14f, 0.12f, 1.0f),
            std::clamp(1.0f - c.g * 0.55f + 0.10f, 0.12f, 1.0f),
            std::clamp(1.0f - c.b * 0.40f + 0.22f, 0.22f, 1.0f),
            1.0f);
    }

    std::wstring formatTimeMs(int64_t ms) {
        if (ms < 0) ms = 0;
        int64_t sec = ms / 1000;
        int64_t mins = sec / 60;
        int64_t rem = sec % 60;
        wchar_t buf[24] = {};
        std::swprintf(buf, ARRAYSIZE(buf), L"%lld:%02lld", mins, rem);
        return buf;
    }

    void setEllipsis(IDWriteFactory* fac, IDWriteTextFormat* fmt) {
        if (!fac || !fmt) return;
        ComPtr<IDWriteInlineObject> ell;
        if (SUCCEEDED(fac->CreateEllipsisTrimmingSign(fmt, &ell))) {
            DWRITE_TRIMMING trim = { DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0 };
            fmt->SetTrimming(&trim, ell.Get());
        }
        fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    }
}

LRESULT CALLBACK DesktopLayerOverlay::sWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    DesktopLayerOverlay* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = reinterpret_cast<DesktopLayerOverlay*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        if (self) self->m_hwnd = hwnd;
    } else {
        self = reinterpret_cast<DesktopLayerOverlay*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    if (self) return self->handleMessage(msg, wParam, lParam);
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT DesktopLayerOverlay::handleMessage(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_NCHITTEST:
        return m_isClickThrough ? HTTRANSPARENT : HTCLIENT;

    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;

    case WM_SYSCOMMAND:
        if ((wParam & 0xFFF0) == SC_MINIMIZE) return 0;
        break;

    case WM_WINDOWPOSCHANGING:
        if (lParam) {
            auto* wp = reinterpret_cast<WINDOWPOS*>(lParam);
            wp->hwndInsertAfter = HWND_BOTTOM;
            wp->flags &= ~SWP_NOZORDER;
            wp->flags |= SWP_NOACTIVATE;
            return 0;
        }
        break;

    case WM_SETCURSOR:
        if (LOWORD(lParam) == HTCLIENT && m_hoveredBtn >= 0) {
            SetCursor(LoadCursor(nullptr, IDC_HAND));
            return TRUE;
        }
        break;

    case WM_LBUTTONDOWN: {
        float lx = static_cast<float>(GET_X_LPARAM(lParam)) * 96.0f / std::max(48.0f, m_dpi);
        float ly = static_cast<float>(GET_Y_LPARAM(lParam)) * 96.0f / std::max(48.0f, m_dpi);
        int hit = hitTestMediaControl(lx, ly);
        if (hit >= 0) {
            m_pressedBtn = hit;
            SetCapture(m_hwnd);
        }
        return 0;
    }

    case WM_LBUTTONUP: {
        if (m_pressedBtn >= 0) {
            int pressed = m_pressedBtn;
            m_pressedBtn = -1;
            ReleaseCapture();

            float lx = static_cast<float>(GET_X_LPARAM(lParam)) * 96.0f / std::max(48.0f, m_dpi);
            float ly = static_cast<float>(GET_Y_LPARAM(lParam)) * 96.0f / std::max(48.0f, m_dpi);
            if (hitTestMediaControl(lx, ly) == pressed && m_cmdHwnd) {
                PostMessageW(m_cmdHwnd, WM_DESKTOP_MEDIA_CMD, static_cast<WPARAM>(pressed), 0);
            }
        }
        return 0;
    }

    case WM_CAPTURECHANGED:
        m_pressedBtn = -1;
        return 0;
    }
    return DefWindowProcW(m_hwnd, msg, wParam, lParam);
}

void DesktopLayerOverlay::updateClickThrough(bool clickThrough) {
    if (!m_hwnd || m_isClickThrough == clickThrough) return;
    m_isClickThrough = clickThrough;

    LONG_PTR exStyle = GetWindowLongPtrW(m_hwnd, GWL_EXSTYLE);
    if (clickThrough) {
        exStyle |= WS_EX_TRANSPARENT;
    } else {
        exStyle &= ~WS_EX_TRANSPARENT;
    }
    SetWindowLongPtrW(m_hwnd, GWL_EXSTYLE, exStyle);
    SetWindowPos(m_hwnd, HWND_BOTTOM, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}

int DesktopLayerOverlay::hitTestMediaControl(float lx, float ly) const {
    if (!m_controlsActive) return -1;
    if (ptInRect(lx, ly, m_prevBtnRect)) return 0;
    if (ptInRect(lx, ly, m_playBtnRect)) return 1;
    if (ptInRect(lx, ly, m_nextBtnRect)) return 2;
    return -1;
}

void DesktopLayerOverlay::pollMediaControlsHover() {
    if (!m_controlsActive || !m_visible) {
        m_hoveredBtn = -1;
        m_pressedBtn = -1;
        updateClickThrough(true);
        return;
    }

    POINT pt = {};
    if (!GetCursorPos(&pt)) {
        m_hoveredBtn = -1;
        updateClickThrough(true);
        return;
    }

    float lx = static_cast<float>(pt.x - m_winLeft) * 96.0f / std::max(48.0f, m_dpi);
    float ly = static_cast<float>(pt.y - m_winTop) * 96.0f / std::max(48.0f, m_dpi);
    int hit = hitTestMediaControl(lx, ly);

    if (hit >= 0 && (m_pressedBtn >= 0 || isDesktopExposedAt(pt, m_hwnd))) {
        m_hoveredBtn = hit;
        updateClickThrough(false);
    } else {
        m_hoveredBtn = -1;
        if (m_pressedBtn < 0) {
            updateClickThrough(true);
        }
    }
}

bool DesktopLayerOverlay::initialize(HINSTANCE hInstance, HWND cmdHwnd,
                                     const RECT& monitorRect, float dpi) {
    if (!hInstance) hInstance = GetModuleHandleW(nullptr);
    if (dpi < 48.0f) dpi = 96.0f;
    m_cmdHwnd = cmdHwnd;

    WNDCLASSEXW existing = {};
    if (!GetClassInfoExW(hInstance, kDesktopLayerClassName, &existing)) {
        WNDCLASSEXW wc = {};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = sWndProc;
        wc.hInstance = hInstance;
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        wc.lpszClassName = kDesktopLayerClassName;
        RegisterClassExW(&wc);
    }

    int w = std::max(1, static_cast<int>(monitorRect.right - monitorRect.left));
    int h = std::max(1, static_cast<int>(monitorRect.bottom - monitorRect.top));

    m_winLeft = monitorRect.left;
    m_winTop  = monitorRect.top;

    DWORD exStyle = WS_EX_TOOLWINDOW | WS_EX_NOREDIRECTIONBITMAP |
                    WS_EX_NOACTIVATE | WS_EX_LAYERED | WS_EX_TRANSPARENT;

    HWND desktopOwner = findDesktopHost();
    m_hwnd = CreateWindowExW(
        exStyle, kDesktopLayerClassName, L"Viz-Notch Desktop Layer", WS_POPUP,
        monitorRect.left, monitorRect.top, w, h,
        desktopOwner, nullptr, hInstance, this);
    if (!m_hwnd) return false;

    if (!createDeviceResources()) return false;
    createCosmicShaders();
    if (!createSwapChain(static_cast<UINT>(w), static_cast<UINT>(h), dpi)) return false;

    m_physW = static_cast<UINT>(w);
    m_physH = static_cast<UINT>(h);
    m_dpi = dpi;
    m_logW = static_cast<float>(w) * 96.0f / dpi;
    m_logH = static_cast<float>(h) * 96.0f / dpi;
    m_visible = false;
    m_isClickThrough = true;

    initParticles();
    return true;
}

void DesktopLayerOverlay::initParticles() {
    m_particles.clear();
    m_particles.reserve(48);
    uint32_t seed = 0x5A17C93u;
    auto nextF = [&]() -> float {
        seed = seed * 1664525u + 1013904223u;
        return static_cast<float>((seed >> 8) & 0xFFFFu) / 65535.0f;
    };

    for (int i = 0; i < 48; ++i) {
        Particle pt;
        pt.x = nextF();
        pt.y = nextF();
        pt.depth = 0.25f + nextF() * 0.75f;
        pt.isBokeh = false;
        pt.radius = 0.85f + nextF() * 1.45f;
        pt.speedY = 0.010f * (0.45f + pt.depth);
        pt.driftPhase = nextF() * 6.283185f;
        pt.alpha = 0.24f + nextF() * 0.42f;
        m_particles.push_back(pt);
    }
}

bool DesktopLayerOverlay::createDeviceResources() {
    UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
    D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0 };

    if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags,
                                 levels, ARRAYSIZE(levels), D3D11_SDK_VERSION,
                                 &m_d3dDevice, nullptr, &m_d3dContext))) {
        return false;
    }

    if (FAILED(m_d3dDevice.As(&m_dxgiDevice))) return false;
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, m_d2dFactory.GetAddressOf()))) return false;
    if (FAILED(m_d2dFactory->CreateDevice(m_dxgiDevice.Get(), &m_d2dDevice))) return false;
    if (FAILED(m_d2dDevice->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &m_d2dContext))) return false;

    m_d2dContext->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    m_d2dContext->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);

    m_d2dContext->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f), &m_solidBrush);

    D2D1_STROKE_STYLE_PROPERTIES sp = D2D1::StrokeStyleProperties(
        D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND,
        D2D1_LINE_JOIN_ROUND);
    m_d2dFactory->CreateStrokeStyle(sp, nullptr, 0, &m_roundStroke);

    if (SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
            reinterpret_cast<IUnknown**>(m_dwrite.GetAddressOf())))) {
        m_dwrite->CreateTextFormat(L"Segoe UI Variable Display", nullptr,
            DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
            22.0f, L"en-US", &m_titleFmt);
        setEllipsis(m_dwrite.Get(), m_titleFmt.Get());

        m_dwrite->CreateTextFormat(L"Segoe UI Variable Text", nullptr,
            DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
            14.0f, L"en-US", &m_artistFmt);
        setEllipsis(m_dwrite.Get(), m_artistFmt.Get());

        m_dwrite->CreateTextFormat(L"Segoe UI Variable Text", nullptr,
            DWRITE_FONT_WEIGHT_MEDIUM, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
            11.0f, L"en-US", &m_metaFmt);
        setEllipsis(m_dwrite.Get(), m_metaFmt.Get());

        m_dwrite->CreateTextFormat(L"Segoe UI Variable Text", nullptr,
            DWRITE_FONT_WEIGHT_MEDIUM, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
            11.0f, L"en-US", &m_metaRightFmt);
        if (m_metaRightFmt) {
            m_metaRightFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
            m_metaRightFmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        }

        m_dwrite->CreateTextFormat(L"Segoe UI Variable Display", nullptr,
            DWRITE_FONT_WEIGHT_BOLD, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
            17.0f, L"en-US", &m_telValFmt);
        if (m_telValFmt) {
            m_telValFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            m_telValFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        }

        m_dwrite->CreateTextFormat(L"Segoe UI Variable Text", nullptr,
            DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
            10.5f, L"en-US", &m_telLblFmt);
        if (m_telLblFmt) {
            m_telLblFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            m_telLblFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        }

        m_clock.initialize(m_d2dFactory.Get(), m_d2dContext.Get(), m_dwrite.Get());
        m_liveLyrics.initialize(m_d2dFactory.Get(), m_d2dContext.Get(), m_dwrite.Get());
    }

    CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                     IID_PPV_ARGS(&m_wicFactory));
    return true;
}

bool DesktopLayerOverlay::createCosmicShaders() {
    if (!m_d3dDevice) return false;

    auto compile = [&](const std::string& src, const char* entry, const char* profile, ComPtr<ID3DBlob>& out) -> bool {
        ComPtr<ID3DBlob> err;
        HRESULT hr = D3DCompile(src.data(), src.size(), nullptr, nullptr, nullptr,
                                entry, profile, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &out, &err);
        return SUCCEEDED(hr) && out;
    };

    ComPtr<ID3DBlob> vsBlob;
    if (!compile(kCommonHlsl, "VS_Main", "vs_5_0", vsBlob)) return false;
    if (FAILED(m_d3dDevice->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(),
                                               nullptr, &m_fullscreenVS))) {
        return false;
    }

    ComPtr<ID3DBlob> psBlob;
    if (compile(std::string(kCommonHlsl) + kEventHorizonHlsl, "PS_EventHorizon", "ps_5_0", psBlob)) {
        m_d3dDevice->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(),
                                       nullptr, &m_eventHorizonPS);
    }
    psBlob.Reset();
    if (compile(std::string(kCommonHlsl) + kSolarEclipseHlsl, "PS_SolarEclipse", "ps_5_0", psBlob)) {
        m_d3dDevice->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(),
                                       nullptr, &m_solarEclipsePS);
    }
    psBlob.Reset();
    if (compile(std::string(kCommonHlsl) + kCelestialOrreryHlsl, "PS_CelestialOrrery", "ps_5_0", psBlob)) {
        m_d3dDevice->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(),
                                       nullptr, &m_celestialOrreryPS);
    }

    D3D11_BUFFER_DESC cbd = {};
    cbd.ByteWidth = sizeof(CosmicCB);
    cbd.Usage = D3D11_USAGE_DYNAMIC;
    cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    m_d3dDevice->CreateBuffer(&cbd, nullptr, &m_cosmicCB);

    return (m_fullscreenVS && m_cosmicCB);
}

bool DesktopLayerOverlay::createSwapChain(UINT physW, UINT physH, float dpi) {
    if (dpi < 48.0f) dpi = 96.0f;

    ComPtr<IDXGIAdapter> adapter;
    ComPtr<IDXGIFactory2> factory;
    if (FAILED(m_dxgiDevice->GetAdapter(&adapter))) return false;
    if (FAILED(adapter->GetParent(IID_PPV_ARGS(&factory)))) return false;

    DXGI_SWAP_CHAIN_DESC1 desc = {};
    desc.Width = physW;
    desc.Height = physH;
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
    if (SUCCEEDED(m_swapChain->GetBuffer(0, IID_PPV_ARGS(&backTex)))) {
        m_d3dDevice->CreateRenderTargetView(backTex.Get(), nullptr, &m_rtv);
    }

    ComPtr<IDXGISurface> surface;
    if (FAILED(m_swapChain->GetBuffer(0, IID_PPV_ARGS(&surface)))) return false;

    D2D1_BITMAP_PROPERTIES1 props = D2D1::BitmapProperties1(
        D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        dpi, dpi);

    if (FAILED(m_d2dContext->CreateBitmapFromDxgiSurface(surface.Get(), &props, &m_d2dTarget))) {
        return false;
    }
    m_d2dContext->SetTarget(m_d2dTarget.Get());
    m_d2dContext->SetUnitMode(D2D1_UNIT_MODE_DIPS);
    m_d2dContext->SetDpi(dpi, dpi);

    if (FAILED(DCompositionCreateDevice(m_dxgiDevice.Get(), IID_PPV_ARGS(&m_dcompDevice)))) return false;
    if (FAILED(m_dcompDevice->CreateTargetForHwnd(m_hwnd, TRUE, &m_dcompTarget))) return false;
    if (FAILED(m_dcompDevice->CreateVisual(&m_dcompVisual))) return false;

    m_dcompVisual->SetContent(m_swapChain.Get());
    m_dcompTarget->SetRoot(m_dcompVisual.Get());
    m_dcompDevice->Commit();
    return true;
}

bool DesktopLayerOverlay::resizeSwapChain(UINT physW, UINT physH, float dpi) {
    if (!m_swapChain || !m_d2dContext || physW == 0 || physH == 0) return false;
    if (dpi < 48.0f) dpi = 96.0f;

    if (m_d3dContext) {
        ID3D11RenderTargetView* nullRtv = nullptr;
        m_d3dContext->OMSetRenderTargets(1, &nullRtv, nullptr);
    }
    m_rtv.Reset();
    m_d2dContext->SetTarget(nullptr);
    m_d2dTarget.Reset();

    if (FAILED(m_swapChain->ResizeBuffers(2, physW, physH, DXGI_FORMAT_B8G8R8A8_UNORM, 0))) {
        return false;
    }

    ComPtr<ID3D11Texture2D> backTex;
    if (SUCCEEDED(m_swapChain->GetBuffer(0, IID_PPV_ARGS(&backTex)))) {
        m_d3dDevice->CreateRenderTargetView(backTex.Get(), nullptr, &m_rtv);
    }

    ComPtr<IDXGISurface> surface;
    if (FAILED(m_swapChain->GetBuffer(0, IID_PPV_ARGS(&surface)))) return false;

    D2D1_BITMAP_PROPERTIES1 props = D2D1::BitmapProperties1(
        D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        dpi, dpi);

    if (FAILED(m_d2dContext->CreateBitmapFromDxgiSurface(surface.Get(), &props, &m_d2dTarget))) {
        return false;
    }
    m_d2dContext->SetTarget(m_d2dTarget.Get());
    m_d2dContext->SetUnitMode(D2D1_UNIT_MODE_DIPS);
    m_d2dContext->SetDpi(dpi, dpi);

    if (m_dcompDevice) {
        m_dcompDevice->Commit();
    }

    m_physW = physW;
    m_physH = physH;
    m_dpi = dpi;
    m_logW = static_cast<float>(physW) * 96.0f / dpi;
    m_logH = static_cast<float>(physH) * 96.0f / dpi;
    return true;
}

void DesktopLayerOverlay::setMonitorRect(const RECT& monitorRect, float dpi) {
    if (!m_hwnd) return;
    if (dpi < 48.0f) dpi = 96.0f;

    m_winLeft = monitorRect.left;
    m_winTop  = monitorRect.top;

    UINT w = static_cast<UINT>(std::max(1, static_cast<int>(monitorRect.right - monitorRect.left)));
    UINT h = static_cast<UINT>(std::max(1, static_cast<int>(monitorRect.bottom - monitorRect.top)));

    SetWindowPos(m_hwnd, HWND_BOTTOM,
                 monitorRect.left, monitorRect.top,
                 static_cast<int>(w), static_cast<int>(h),
                 SWP_NOACTIVATE);

    if (w != m_physW || h != m_physH || std::fabs(dpi - m_dpi) > 0.5f) {
        resizeSwapChain(w, h, dpi);
    }
}

void DesktopLayerOverlay::updateAlbumArt(const std::vector<uint8_t>& bytes, uint64_t version) {
    if (version == m_loadedArtVersion) return;
    m_loadedArtVersion = version;
    m_albumArt.Reset();

    if (bytes.empty() || !m_wicFactory || !m_d2dContext) return;

    ComPtr<IWICStream> stream;
    if (FAILED(m_wicFactory->CreateStream(&stream))) return;
    if (FAILED(stream->InitializeFromMemory(
            const_cast<BYTE*>(bytes.data()), static_cast<DWORD>(bytes.size())))) return;

    ComPtr<IWICBitmapDecoder> decoder;
    if (FAILED(m_wicFactory->CreateDecoderFromStream(
            stream.Get(), nullptr, WICDecodeMetadataCacheOnLoad, &decoder))) return;

    ComPtr<IWICBitmapFrameDecode> frame;
    if (FAILED(decoder->GetFrame(0, &frame))) return;

    ComPtr<IWICFormatConverter> converter;
    if (FAILED(m_wicFactory->CreateFormatConverter(&converter))) return;
    if (FAILED(converter->Initialize(
            frame.Get(), GUID_WICPixelFormat32bppPBGRA,
            WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) return;

    m_d2dContext->CreateBitmapFromWicBitmap(converter.Get(), nullptr, &m_albumArt);
}

void DesktopLayerOverlay::resolvePalette(const DesktopLayerRenderParams& p,
                                         D2D1_COLOR_F& outPrimary,
                                         D2D1_COLOR_F& outSecondary,
                                         D2D1_COLOR_F& outTertiary) const {
    switch (p.colorTheme) {
    case 1:
        outPrimary   = D2D1::ColorF(0.36f, 0.24f, 0.96f, 1.0f);
        outSecondary = D2D1::ColorF(0.10f, 0.78f, 0.98f, 1.0f);
        outTertiary  = D2D1::ColorF(0.74f, 0.20f, 0.90f, 1.0f);
        return;
    case 2:
        outPrimary   = D2D1::ColorF(0.05f, 0.92f, 1.00f, 1.0f);
        outSecondary = D2D1::ColorF(1.00f, 0.16f, 0.72f, 1.0f);
        outTertiary  = D2D1::ColorF(0.45f, 0.24f, 1.00f, 1.0f);
        return;
    case 3:
        outPrimary   = D2D1::ColorF(1.00f, 0.34f, 0.24f, 1.0f);
        outSecondary = D2D1::ColorF(1.00f, 0.72f, 0.18f, 1.0f);
        outTertiary  = D2D1::ColorF(0.84f, 0.18f, 0.56f, 1.0f);
        return;
    case 4:
        outPrimary   = D2D1::ColorF(0.14f, 0.92f, 0.56f, 1.0f);
        outSecondary = D2D1::ColorF(0.10f, 0.68f, 0.96f, 1.0f);
        outTertiary  = D2D1::ColorF(0.18f, 0.45f, 0.85f, 1.0f);
        return;
    case 5:
        outPrimary   = D2D1::ColorF(0.82f, 0.86f, 0.94f, 1.0f);
        outSecondary = D2D1::ColorF(0.55f, 0.60f, 0.72f, 1.0f);
        outTertiary  = D2D1::ColorF(0.38f, 0.42f, 0.54f, 1.0f);
        return;
    case 6:
        outPrimary   = D2D1::ColorF(0.42f, 0.28f, 0.96f, 1.0f);
        outSecondary = D2D1::ColorF(0.92f, 0.24f, 0.68f, 1.0f);
        outTertiary  = D2D1::ColorF(0.12f, 0.80f, 0.94f, 1.0f);
        return;
    case 7:
        outPrimary   = D2D1::ColorF(1.00f, 0.52f, 0.14f, 1.0f);
        outSecondary = D2D1::ColorF(1.00f, 0.84f, 0.32f, 1.0f);
        outTertiary  = D2D1::ColorF(0.76f, 0.12f, 0.10f, 1.0f);
        return;
    case 8:
        outPrimary   = D2D1::ColorF(0.95f, 0.72f, 0.44f, 1.0f);
        outSecondary = D2D1::ColorF(0.58f, 0.78f, 1.00f, 1.0f);
        outTertiary  = D2D1::ColorF(0.16f, 0.22f, 0.38f, 1.0f);
        return;
    case 9:
        outPrimary   = D2D1::ColorF(0.96f, 0.34f, 0.14f, 1.0f);
        outSecondary = D2D1::ColorF(1.00f, 0.78f, 0.56f, 1.0f);
        outTertiary  = D2D1::ColorF(0.54f, 0.08f, 0.04f, 1.0f);
        return;
    case 10:
        outPrimary   = D2D1::ColorF(0.46f, 0.84f, 1.00f, 1.0f);
        outSecondary = D2D1::ColorF(0.94f, 0.97f, 1.00f, 1.0f);
        outTertiary  = D2D1::ColorF(0.46f, 0.26f, 0.94f, 1.0f);
        return;
    case 11:
        outPrimary   = D2D1::ColorF(0.96f, 0.68f, 0.24f, 1.0f);
        outSecondary = D2D1::ColorF(1.00f, 0.92f, 0.76f, 1.0f);
        outTertiary  = D2D1::ColorF(0.26f, 0.16f, 0.08f, 1.0f);
        return;
    default:
        if (p.hasMedia) {
            outPrimary = p.albumAccent;
            outSecondary = complementOf(p.albumAccent);
            outTertiary = D2D1::ColorF(
                std::clamp((outPrimary.r + outSecondary.r) * 0.5f, 0.1f, 1.0f),
                std::clamp(outPrimary.g * 0.65f + 0.12f, 0.1f, 1.0f),
                std::clamp(outSecondary.b * 0.85f + 0.15f, 0.15f, 1.0f),
                1.0f);
        } else if (p.mode == DesktopMode::EventHorizon) {
            outPrimary   = D2D1::ColorF(0.95f, 0.72f, 0.44f, 1.0f);
            outSecondary = D2D1::ColorF(0.58f, 0.78f, 1.00f, 1.0f);
            outTertiary  = D2D1::ColorF(0.14f, 0.20f, 0.36f, 1.0f);
        } else if (p.mode == DesktopMode::SolarEclipse) {
            outPrimary   = D2D1::ColorF(1.00f, 0.44f, 0.12f, 1.0f);
            outSecondary = D2D1::ColorF(1.00f, 0.90f, 0.72f, 1.0f);
            outTertiary  = D2D1::ColorF(0.58f, 0.09f, 0.03f, 1.0f);
        } else if (p.mode == DesktopMode::CelestialOrrery) {
            outPrimary   = D2D1::ColorF(0.96f, 0.68f, 0.24f, 1.0f);
            outSecondary = D2D1::ColorF(1.00f, 0.94f, 0.78f, 1.0f);
            outTertiary  = D2D1::ColorF(0.54f, 0.28f, 0.06f, 1.0f);
        } else {
            outPrimary   = D2D1::ColorF(0.36f, 0.24f, 0.96f, 1.0f);
            outSecondary = D2D1::ColorF(0.10f, 0.78f, 0.98f, 1.0f);
            outTertiary  = D2D1::ColorF(0.74f, 0.20f, 0.90f, 1.0f);
        }
        return;
    }
}

D2D1_POINT_2F DesktopLayerOverlay::computeAnchor(int position, float widgetW, float widgetH) const {
    const float marginX = 56.0f;
    const float marginTop = 92.0f;
    const float marginBot = 96.0f;

    switch (position) {
    case 1: return { marginX + widgetW * 0.5f, m_logH - marginBot - widgetH * 0.5f };
    case 2: return { m_logW - marginX - widgetW * 0.5f, m_logH - marginBot - widgetH * 0.5f };
    case 3: return { marginX + widgetW * 0.5f, marginTop + widgetH * 0.5f };
    case 4: return { m_logW - marginX - widgetW * 0.5f, marginTop + widgetH * 0.5f };
    default: return { m_logW * 0.5f, m_logH * 0.50f };
    }
}

D2D1_POINT_2F DesktopLayerOverlay::computeClockAnchor(int pos) const {
    switch (pos) {
    case 1: return { m_logW * 0.5f, m_logH * 0.44f };
    case 2: return { 230.0f, m_logH - 185.0f };
    case 3: return { m_logW - 230.0f, m_logH - 185.0f };
    case 4: return { m_logW - 230.0f, 185.0f };
    default: return { m_logW * 0.5f, 175.0f };
    }
}

D2D1_POINT_2F DesktopLayerOverlay::computeTelemetryAnchor(int pos, float w, float h) const {
    const float mx = 42.0f;
    const float mTop = 78.0f;
    const float mBot = 86.0f;
    switch (pos) {
    case 0: return { mx + w * 0.5f, mTop + h * 0.5f };
    case 1: return { m_logW - mx - w * 0.5f, mTop + h * 0.5f };
    case 3: return { m_logW - mx - w * 0.5f, m_logH - mBot - h * 0.5f };
    case 4: return { m_logW * 0.5f, mTop + h * 0.5f };
    default: return { mx + w * 0.5f, m_logH - mBot - h * 0.5f };
    }
}

void DesktopLayerOverlay::renderCosmicShaderPass(const DesktopLayerRenderParams& p,
                                                 D2D1_COLOR_F c1, D2D1_COLOR_F c2, D2D1_COLOR_F c3,
                                                 float anchorX, float anchorY, float masterAlpha) {
    if (!m_d3dContext || !m_rtv || !m_fullscreenVS || !m_cosmicCB) return;

    ID3D11PixelShader* ps = nullptr;
    if (p.mode == DesktopMode::EventHorizon)         ps = m_eventHorizonPS.Get();
    else if (p.mode == DesktopMode::SolarEclipse)    ps = m_solarEclipsePS.Get();
    else if (p.mode == DesktopMode::CelestialOrrery) ps = m_celestialOrreryPS.Get();
    if (!ps) return;

    const float dpiScale = m_dpi / 96.0f;
    const float sc = std::clamp(p.scale, 0.60f, 1.40f);
    float songProg = (p.hasMedia && p.durationMs > 0)
        ? std::clamp(static_cast<float>(p.positionMs) / static_cast<float>(p.durationMs), 0.0f, 1.0f)
        : 0.5f;

    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (SUCCEEDED(m_d3dContext->Map(m_cosmicCB.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        auto* cb = reinterpret_cast<CosmicCB*>(mapped.pData);
        cb->resX = static_cast<float>(m_physW);
        cb->resY = static_cast<float>(m_physH);
        cb->time = p.animTime;
        cb->scale = sc * dpiScale;

        cb->centerX = anchorX * dpiScale;
        cb->centerY = anchorY * dpiScale;
        cb->opacity = masterAlpha;
        cb->backdrop = p.ambientBackdrop ? 1.0f : 0.0f;

        cb->bass = p.audioReactive ? m_bassSmooth : 0.0f;
        cb->energy = p.audioReactive ? m_energySmooth : 0.0f;
        cb->beat = p.audioReactive ? m_beatShockwave : 0.0f;
        cb->songProg = songProg;

        cb->c1R = c1.r; cb->c1G = c1.g; cb->c1B = c1.b; cb->details = p.vinylDetails ? 1.0f : 0.0f;
        cb->c2R = c2.r; cb->c2G = c2.g; cb->c2B = c2.b; cb->showStars = p.showParticles ? 1.0f : 0.0f;
        cb->c3R = c3.r; cb->c3G = c3.g; cb->c3B = c3.b; cb->playing = (p.hasMedia && p.isPlaying) ? 1.0f : 0.0f;
        m_d3dContext->Unmap(m_cosmicCB.Get(), 0);
    }

    const float clearCol[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    ID3D11RenderTargetView* rtv = m_rtv.Get();
    m_d3dContext->OMSetRenderTargets(1, &rtv, nullptr);
    m_d3dContext->ClearRenderTargetView(rtv, clearCol);

    D3D11_VIEWPORT vp = { 0.0f, 0.0f, static_cast<float>(m_physW), static_cast<float>(m_physH), 0.0f, 1.0f };
    m_d3dContext->RSSetViewports(1, &vp);
    m_d3dContext->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
    m_d3dContext->IASetInputLayout(nullptr);
    m_d3dContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

    m_d3dContext->VSSetShader(m_fullscreenVS.Get(), nullptr, 0);
    m_d3dContext->PSSetShader(ps, nullptr, 0);
    ID3D11Buffer* cbs[1] = { m_cosmicCB.Get() };
    m_d3dContext->PSSetConstantBuffers(0, 1, cbs);

    m_d3dContext->Draw(3, 0);

    ID3D11RenderTargetView* nullRtv = nullptr;
    m_d3dContext->OMSetRenderTargets(1, &nullRtv, nullptr);
}

void DesktopLayerOverlay::drawAmbientAura(const DesktopLayerRenderParams& p,
                                          D2D1_COLOR_F c1, D2D1_COLOR_F c2, D2D1_COLOR_F c3, float alpha) {
    const float t = p.animTime;
    const float sc = std::clamp(p.scale, 0.60f, 1.40f);
    const float bass = p.audioReactive ? m_bassSmooth    : 0.0f;
    const float beat = p.audioReactive ? m_beatShockwave : 0.0f;

    const float cx = m_logW * 0.5f;
    const float cy = m_logH * 0.5f;

    const float radiusScale = 1.0f + 0.36f * bass + 0.20f * beat;
    const float strength    = (0.24f + 0.44f * bass + 0.24f * beat) * alpha;

    auto drawOrb = [&](float ox, float oy, float rx, float ry, D2D1_COLOR_F col, float a) {
        float ca = std::clamp(a, 0.0f, 0.78f);
        D2D1_GRADIENT_STOP stops[3] = {
            { 0.00f, D2D1::ColorF(col.r, col.g, col.b, ca) },
            { 0.45f, D2D1::ColorF(col.r, col.g, col.b, ca * 0.34f) },
            { 1.00f, D2D1::ColorF(col.r, col.g, col.b, 0.0f) }
        };
        ComPtr<ID2D1GradientStopCollection> scCol;
        ComPtr<ID2D1RadialGradientBrush> br;
        if (SUCCEEDED(m_d2dContext->CreateGradientStopCollection(stops, 3, &scCol)) &&
            SUCCEEDED(m_d2dContext->CreateRadialGradientBrush(
                D2D1::RadialGradientBrushProperties({ ox, oy }, { 0.0f, 0.0f }, rx, ry),
                scCol.Get(), &br))) {
            m_d2dContext->FillEllipse(D2D1::Ellipse({ ox, oy }, rx, ry), br.Get());
        }
    };

    const float baseR = std::min(m_logW, m_logH) * 0.32f * sc * radiusScale;
    const float driftX = m_logW * 0.055f;
    const float driftY = m_logH * 0.045f;

    drawOrb(cx - driftX * (0.75f + 0.45f * std::sin(t * 0.32f)),
            cy + driftY * std::cos(t * 0.27f),
            baseR * 1.05f, baseR * 0.88f, c1, strength);

    drawOrb(cx + driftX * (0.75f + 0.45f * std::cos(t * 0.29f + 1.1f)),
            cy - driftY * std::sin(t * 0.24f + 0.6f),
            baseR * 1.00f, baseR * 0.84f, c2, strength * 0.94f);

    drawOrb(cx + driftX * 0.55f * std::sin(t * 0.21f + 2.2f),
            cy + driftY * 0.65f * std::cos(t * 0.25f + 1.7f),
            baseR * 0.86f, baseR * 0.78f, c3, strength * 0.78f);

    if (bass > 0.02f || beat > 0.02f) {
        float coreR = baseR * (0.48f + 0.28f * bass + 0.16f * beat);
        float coreA = std::clamp((0.28f * bass + 0.36f * beat) * alpha, 0.0f, 0.68f);
        drawOrb(cx, cy, coreR, coreR * 0.92f, c2, coreA);
    }
}

void DesktopLayerOverlay::drawParticles(D2D1_COLOR_F c1, D2D1_COLOR_F c2, D2D1_COLOR_F c3,
                                        float animTime, float alpha, bool audioReactive) {
    const float bass = audioReactive ? m_bassSmooth : 0.0f;
    const float beat = audioReactive ? m_beatShockwave : 0.0f;

    for (size_t i = 0; i < m_particles.size(); ++i) {
        const auto& pt = m_particles[i];
        float sway = (0.014f + 0.008f * bass) * std::sin(animTime * (0.50f + pt.depth * 0.35f) + pt.driftPhase);
        float px = std::fmod(pt.x + sway + 1.0f, 1.0f) * m_logW;
        float py = std::fmod(pt.y - m_particleDrift * pt.speedY, 1.0f);
        if (py < 0.0f) py += 1.0f;
        py *= m_logH;

        float twinkle = 0.55f + 0.45f * std::sin(animTime * (1.4f + pt.depth) + pt.driftPhase * 2.0f);
        float reactScale = 1.0f + (0.65f * bass + 0.45f * beat) * pt.depth;
        float reactAlpha = std::clamp(pt.alpha * twinkle * (0.65f + 0.85f * bass + 0.55f * beat) * alpha, 0.0f, 0.95f);

        D2D1_COLOR_F col = (i % 3 == 0) ? c1 : ((i % 3 == 1) ? c2 : c3);
        float r = pt.radius * reactScale;

        if (bass > 0.18f && pt.depth > 0.50f) {
            float trailLen = (4.0f + 18.0f * bass) * pt.depth;
            m_solidBrush->SetColor(col);
            m_solidBrush->SetOpacity(reactAlpha * 0.32f);
            m_d2dContext->DrawLine({ px, py }, { px, py + trailLen },
                                   m_solidBrush.Get(), r * 0.75f, m_roundStroke.Get());
        }

        m_solidBrush->SetColor(col);
        m_solidBrush->SetOpacity(reactAlpha * 0.24f);
        m_d2dContext->FillEllipse(D2D1::Ellipse({ px, py }, r * 1.9f, r * 1.9f), m_solidBrush.Get());

        m_solidBrush->SetColor(D2D1::ColorF(
            std::min(1.0f, col.r + 0.40f),
            std::min(1.0f, col.g + 0.40f),
            std::min(1.0f, col.b + 0.40f), 1.0f));
        m_solidBrush->SetOpacity(reactAlpha);
        m_d2dContext->FillEllipse(D2D1::Ellipse({ px, py }, r, r), m_solidBrush.Get());
    }
}

void DesktopLayerOverlay::drawVinylDisc(float cx, float cy, float r, float angleDeg,
                                        D2D1_COLOR_F accent, float alpha) {
    {
        D2D1_GRADIENT_STOP stops[2] = {
            { 0.70f, D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.52f * alpha) },
            { 1.00f, D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f) }
        };
        ComPtr<ID2D1GradientStopCollection> sc;
        ComPtr<ID2D1RadialGradientBrush> br;
        if (SUCCEEDED(m_d2dContext->CreateGradientStopCollection(stops, 2, &sc)) &&
            SUCCEEDED(m_d2dContext->CreateRadialGradientBrush(
                D2D1::RadialGradientBrushProperties({ cx, cy + r * 0.05f }, { 0.0f, 0.0f }, r * 1.14f, r * 1.14f),
                sc.Get(), &br))) {
            m_d2dContext->FillEllipse(D2D1::Ellipse({ cx, cy + r * 0.05f }, r * 1.14f, r * 1.14f), br.Get());
        }
    }

    {
        D2D1_GRADIENT_STOP stops[3] = {
            { 0.00f, D2D1::ColorF(0.06f, 0.065f, 0.08f, alpha) },
            { 0.85f, D2D1::ColorF(0.03f, 0.032f, 0.04f, alpha) },
            { 1.00f, D2D1::ColorF(0.11f, 0.115f, 0.14f, alpha) }
        };
        ComPtr<ID2D1GradientStopCollection> sc;
        ComPtr<ID2D1RadialGradientBrush> br;
        if (SUCCEEDED(m_d2dContext->CreateGradientStopCollection(stops, 3, &sc)) &&
            SUCCEEDED(m_d2dContext->CreateRadialGradientBrush(
                D2D1::RadialGradientBrushProperties({ cx, cy }, { 0.0f, 0.0f }, r, r),
                sc.Get(), &br))) {
            m_d2dContext->FillEllipse(D2D1::Ellipse({ cx, cy }, r, r), br.Get());
        }
    }

    m_solidBrush->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f));
    for (int i = 0; i < 12; ++i) {
        float gr = r * (0.42f + static_cast<float>(i) * 0.046f);
        m_solidBrush->SetOpacity((i % 3 == 0 ? 0.07f : 0.032f) * alpha);
        m_d2dContext->DrawEllipse(D2D1::Ellipse({ cx, cy }, gr, gr), m_solidBrush.Get(), 0.75f);
    }

    {
        ComPtr<ID2D1EllipseGeometry> clipDisc;
        if (SUCCEEDED(m_d2dFactory->CreateEllipseGeometry(D2D1::Ellipse({ cx, cy }, r - 1.0f, r - 1.0f), &clipDisc))) {
            m_d2dContext->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), clipDisc.Get()), nullptr);

            D2D1_GRADIENT_STOP sheenStops[5] = {
                { 0.00f, D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.0f) },
                { 0.38f, D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.0f) },
                { 0.50f, D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.14f * alpha) },
                { 0.62f, D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.0f) },
                { 1.00f, D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.0f) }
            };
            ComPtr<ID2D1GradientStopCollection> sc;
            ComPtr<ID2D1LinearGradientBrush> sheenBr;
            if (SUCCEEDED(m_d2dContext->CreateGradientStopCollection(sheenStops, 5, &sc)) &&
                SUCCEEDED(m_d2dContext->CreateLinearGradientBrush(
                    D2D1::LinearGradientBrushProperties({ cx - r, cy - r }, { cx + r, cy + r }),
                    sc.Get(), &sheenBr))) {
                m_d2dContext->FillEllipse(D2D1::Ellipse({ cx, cy }, r, r), sheenBr.Get());
            }
            m_d2dContext->PopLayer();
        }
    }

    m_solidBrush->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f));
    m_solidBrush->SetOpacity(0.16f * alpha);
    m_d2dContext->DrawEllipse(D2D1::Ellipse({ cx, cy }, r - 0.8f, r - 0.8f), m_solidBrush.Get(), 1.2f);

    const float labelR = r * 0.36f;
    if (m_albumArt) {
        ComPtr<ID2D1BitmapBrush> bmpBr;
        if (SUCCEEDED(m_d2dContext->CreateBitmapBrush(m_albumArt.Get(), &bmpBr))) {
            auto bsz = m_albumArt->GetSize();
            float d = labelR * 2.0f;
            D2D1::Matrix3x2F mat =
                D2D1::Matrix3x2F::Scale(d / bsz.width, d / bsz.height) *
                D2D1::Matrix3x2F::Translation(-labelR, -labelR) *
                D2D1::Matrix3x2F::Rotation(angleDeg) *
                D2D1::Matrix3x2F::Translation(cx, cy);
            bmpBr->SetTransform(mat);
            bmpBr->SetOpacity(alpha);
            m_d2dContext->FillEllipse(D2D1::Ellipse({ cx, cy }, labelR, labelR), bmpBr.Get());
        }
    } else {
        m_solidBrush->SetColor(accent);
        m_solidBrush->SetOpacity(0.75f * alpha);
        m_d2dContext->FillEllipse(D2D1::Ellipse({ cx, cy }, labelR, labelR), m_solidBrush.Get());
    }

    m_solidBrush->SetColor(accent);
    m_solidBrush->SetOpacity(0.55f * alpha);
    m_d2dContext->DrawEllipse(D2D1::Ellipse({ cx, cy }, labelR, labelR), m_solidBrush.Get(), 1.4f);

    m_solidBrush->SetColor(D2D1::ColorF(0.05f, 0.055f, 0.07f, 1.0f));
    m_solidBrush->SetOpacity(alpha);
    m_d2dContext->FillEllipse(D2D1::Ellipse({ cx, cy }, r * 0.055f, r * 0.055f), m_solidBrush.Get());

    m_solidBrush->SetColor(D2D1::ColorF(0.84f, 0.87f, 0.94f, 1.0f));
    m_solidBrush->SetOpacity(0.85f * alpha);
    m_d2dContext->FillEllipse(D2D1::Ellipse({ cx, cy }, r * 0.025f, r * 0.025f), m_solidBrush.Get());
}

void DesktopLayerOverlay::drawTonearm(float vcx, float vcy, float vRadius,
                                      float songProgress, float engage, float alpha) {
    const float pivotX = vcx + vRadius * 0.98f;
    const float pivotY = vcy - vRadius * 0.68f;

    const float targetPlayAngle = 19.0f + std::clamp(songProgress, 0.0f, 1.0f) * 18.0f;
    const float angleDeg = -6.0f + (targetPlayAngle + 6.0f) * std::clamp(engage, 0.0f, 1.0f);

    D2D1_MATRIX_3X2_F prev;
    m_d2dContext->GetTransform(&prev);
    m_d2dContext->SetTransform(D2D1::Matrix3x2F::Rotation(angleDeg, { pivotX, pivotY }) * prev);

    const float armLen = vRadius * 1.18f;
    const float bendY = pivotY + armLen * 0.68f;
    const float tipX  = pivotX - vRadius * 0.24f;
    const float tipY  = pivotY + armLen;

    ComPtr<ID2D1PathGeometry> armPath;
    ComPtr<ID2D1GeometrySink> sink;
    if (SUCCEEDED(m_d2dFactory->CreatePathGeometry(&armPath)) && SUCCEEDED(armPath->Open(&sink))) {
        sink->BeginFigure({ pivotX, pivotY - vRadius * 0.16f }, D2D1_FIGURE_BEGIN_HOLLOW);
        sink->AddLine({ pivotX, bendY });
        sink->AddLine({ tipX, tipY });
        sink->EndFigure(D2D1_FIGURE_END_OPEN);
        sink->Close();

        m_solidBrush->SetColor(D2D1::ColorF(0.0f, 0.0f, 0.0f, 1.0f));
        m_solidBrush->SetOpacity(0.35f * alpha);
        m_d2dContext->DrawGeometry(armPath.Get(), m_solidBrush.Get(), 5.5f, m_roundStroke.Get());

        m_solidBrush->SetColor(D2D1::ColorF(0.84f, 0.87f, 0.92f, 1.0f));
        m_solidBrush->SetOpacity(0.92f * alpha);
        m_d2dContext->DrawGeometry(armPath.Get(), m_solidBrush.Get(), 3.2f, m_roundStroke.Get());
    }

    D2D1_RECT_F cw = D2D1::RectF(pivotX - 6.5f, pivotY - vRadius * 0.26f, pivotX + 6.5f, pivotY - vRadius * 0.12f);
    m_solidBrush->SetColor(D2D1::ColorF(0.28f, 0.30f, 0.36f, 1.0f));
    m_solidBrush->SetOpacity(0.95f * alpha);
    m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(cw, 2.5f, 2.5f), m_solidBrush.Get());

    D2D1_RECT_F head = D2D1::RectF(tipX - 6.0f, tipY - 5.0f, tipX + 6.0f, tipY + 13.0f);
    m_solidBrush->SetColor(D2D1::ColorF(0.16f, 0.17f, 0.21f, 1.0f));
    m_solidBrush->SetOpacity(0.96f * alpha);
    m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(head, 2.5f, 2.5f), m_solidBrush.Get());
    m_solidBrush->SetColor(D2D1::ColorF(0.90f, 0.92f, 0.96f, 1.0f));
    m_solidBrush->SetOpacity(0.45f * alpha);
    m_d2dContext->DrawRoundedRectangle(D2D1::RoundedRect(head, 2.5f, 2.5f), m_solidBrush.Get(), 0.9f);

    m_d2dContext->SetTransform(prev);

    m_solidBrush->SetColor(D2D1::ColorF(0.12f, 0.13f, 0.16f, 1.0f));
    m_solidBrush->SetOpacity(0.95f * alpha);
    m_d2dContext->FillEllipse(D2D1::Ellipse({ pivotX, pivotY }, 12.5f, 12.5f), m_solidBrush.Get());
    m_solidBrush->SetColor(D2D1::ColorF(0.75f, 0.78f, 0.85f, 1.0f));
    m_solidBrush->SetOpacity(0.75f * alpha);
    m_d2dContext->DrawEllipse(D2D1::Ellipse({ pivotX, pivotY }, 12.5f, 12.5f), m_solidBrush.Get(), 1.3f);
    m_d2dContext->FillEllipse(D2D1::Ellipse({ pivotX, pivotY }, 4.5f, 4.5f), m_solidBrush.Get());
}

void DesktopLayerOverlay::drawCardSurface(const D2D1_RECT_F& card, float radius, int cardStyle,
                                          D2D1_COLOR_F accent, float alpha) {
    if (cardStyle == 2) return;

    if (cardStyle == 1) {
        m_solidBrush->SetColor(D2D1::ColorF(
            0.04f + accent.r * 0.12f,
            0.04f + accent.g * 0.12f,
            0.06f + accent.b * 0.14f, 1.0f));
        m_solidBrush->SetOpacity(0.72f * alpha);
        m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(card, radius, radius), m_solidBrush.Get());

        m_solidBrush->SetColor(accent);
        m_solidBrush->SetOpacity(0.28f * alpha);
        m_d2dContext->DrawRoundedRectangle(D2D1::RoundedRect(card, radius, radius), m_solidBrush.Get(), 1.1f);
    } else {
        m_solidBrush->SetColor(D2D1::ColorF(0.045f, 0.050f, 0.072f, 1.0f));
        m_solidBrush->SetOpacity(0.74f * alpha);
        m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(card, radius, radius), m_solidBrush.Get());

        m_solidBrush->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f));
        m_solidBrush->SetOpacity(0.11f * alpha);
        m_d2dContext->DrawRoundedRectangle(D2D1::RoundedRect(card, radius, radius), m_solidBrush.Get(), 1.0f);
    }
}

void DesktopLayerOverlay::drawTrackBlock(const DesktopLayerRenderParams& p, const D2D1_RECT_F& area,
                                         D2D1_COLOR_F accent, float scale, float alpha) {
    if (!m_titleFmt || !m_artistFmt || !m_metaFmt) return;

    const float sc = std::clamp(scale, 0.50f, 1.50f);
    const float localW = std::max(40.0f, (area.right - area.left) / sc);
    const float left = area.left;
    const float right = area.left + localW;

    D2D1_MATRIX_3X2_F prevMat;
    m_d2dContext->GetTransform(&prevMat);
    m_d2dContext->SetTransform(D2D1::Matrix3x2F::Scale(sc, sc, { left, area.top }) * prevMat);

    std::wstring title = p.hasMedia && !p.title.empty() ? p.title : L"Nothing Playing";
    std::wstring artist = p.hasMedia && !p.artist.empty() ? p.artist : L"Viz-Notch Desktop Layer";

    float y = area.top;
    if (p.hasMedia && !p.sourceApp.empty()) {
        m_solidBrush->SetColor(accent);
        m_solidBrush->SetOpacity(0.92f * alpha);
        D2D1_RECT_F srcR = D2D1::RectF(left, y, right, y + 16.0f);
        m_d2dContext->DrawTextW(p.sourceApp.c_str(), static_cast<UINT32>(p.sourceApp.size()),
            m_metaFmt.Get(), srcR, m_solidBrush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
        y += 17.0f;
    }

    m_solidBrush->SetColor(D2D1::ColorF(0.97f, 0.98f, 1.00f, 1.0f));
    m_solidBrush->SetOpacity(alpha);
    D2D1_RECT_F titleR = D2D1::RectF(left, y, right, y + 29.0f);
    m_d2dContext->DrawTextW(title.c_str(), static_cast<UINT32>(title.size()),
        m_titleFmt.Get(), titleR, m_solidBrush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
    y += 28.0f;

    m_solidBrush->SetColor(D2D1::ColorF(0.72f, 0.76f, 0.84f, 1.0f));
    m_solidBrush->SetOpacity(0.90f * alpha);
    D2D1_RECT_F artR = D2D1::RectF(left, y, right, y + 20.0f);
    m_d2dContext->DrawTextW(artist.c_str(), static_cast<UINT32>(artist.size()),
        m_artistFmt.Get(), artR, m_solidBrush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
    y += 24.0f;

    if (p.hasMedia && p.durationMs > 0) {
        float prog = std::clamp(static_cast<float>(p.positionMs) / static_cast<float>(p.durationMs), 0.0f, 1.0f);
        float barH = 3.5f;
        D2D1_RECT_F rail = D2D1::RectF(left, y, right, y + barH);
        m_solidBrush->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f));
        m_solidBrush->SetOpacity(0.16f * alpha);
        m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(rail, barH * 0.5f, barH * 0.5f), m_solidBrush.Get());

        float fillR = left + (right - left) * prog;
        if (fillR > left + 2.0f) {
            m_solidBrush->SetColor(accent);
            m_solidBrush->SetOpacity(0.96f * alpha);
            D2D1_RECT_F fill = D2D1::RectF(left, y, fillR, y + barH);
            m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(fill, barH * 0.5f, barH * 0.5f), m_solidBrush.Get());
        }

        y += 7.5f;
        std::wstring elapsed = formatTimeMs(p.positionMs);
        std::wstring total = formatTimeMs(p.durationMs);
        m_solidBrush->SetColor(D2D1::ColorF(0.68f, 0.72f, 0.80f, 1.0f));
        m_solidBrush->SetOpacity(0.84f * alpha);

        D2D1_RECT_F lTime = D2D1::RectF(left, y, left + 64.0f, y + 16.0f);
        D2D1_RECT_F rTime = D2D1::RectF(right - 64.0f, y, right, y + 16.0f);
        m_d2dContext->DrawTextW(elapsed.c_str(), static_cast<UINT32>(elapsed.size()),
            m_metaFmt.Get(), lTime, m_solidBrush.Get());
        if (m_metaRightFmt) {
            m_d2dContext->DrawTextW(total.c_str(), static_cast<UINT32>(total.size()),
                m_metaRightFmt.Get(), rTime, m_solidBrush.Get());
        }
    }

    m_d2dContext->SetTransform(prevMat);
}

void DesktopLayerOverlay::drawMediaControls(float centerX, float centerY, float scale,
                                            D2D1_COLOR_F accent, bool isPlaying, float alpha) {
    const float sc = std::clamp(scale, 0.60f, 1.40f);
    const float sideR = 16.5f * sc;
    const float playR = 20.5f * sc;
    const float gap = 18.0f * sc;

    const float prevCx = centerX - playR - gap - sideR;
    const float playCx = centerX;
    const float nextCx = centerX + playR + gap + sideR;

    // Record logical hit rects (with slight padding for comfortable clicking)
    const float pad = 3.0f * sc;
    m_prevBtnRect = D2D1::RectF(prevCx - sideR - pad, centerY - sideR - pad, prevCx + sideR + pad, centerY + sideR + pad);
    m_playBtnRect = D2D1::RectF(playCx - playR - pad, centerY - playR - pad, playCx + playR + pad, centerY + playR + pad);
    m_nextBtnRect = D2D1::RectF(nextCx - sideR - pad, centerY - sideR - pad, nextCx + sideR + pad, centerY + sideR + pad);
    m_controlsActive = (alpha > 0.08f);

    auto drawSideButton = [&](int idx, float cx, bool isNext) {
        bool hot = (m_hoveredBtn == idx);
        bool pressed = (m_pressedBtn == idx);
        float r = sideR * (pressed ? 0.92f : (hot ? 1.06f : 1.0f));

        m_solidBrush->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f));
        m_solidBrush->SetOpacity((hot ? 0.22f : 0.10f) * alpha);
        m_d2dContext->FillEllipse(D2D1::Ellipse({ cx, centerY }, r, r), m_solidBrush.Get());

        m_solidBrush->SetOpacity((hot ? 0.34f : 0.14f) * alpha);
        m_d2dContext->DrawEllipse(D2D1::Ellipse({ cx, centerY }, r, r), m_solidBrush.Get(), 1.0f);

        // Vector skip icon (bar + triangle)
        const float dir = isNext ? 1.0f : -1.0f;
        const float sz = 5.4f * sc;
        const float barW = 2.0f * sc;
        const float barX = cx + dir * (sz * 0.72f);

        D2D1_RECT_F barR = D2D1::RectF(barX - barW * 0.5f, centerY - sz, barX + barW * 0.5f, centerY + sz);
        m_solidBrush->SetColor(D2D1::ColorF(0.95f, 0.96f, 1.0f, 1.0f));
        m_solidBrush->SetOpacity((hot ? 1.0f : 0.86f) * alpha);
        m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(barR, 1.0f * sc, 1.0f * sc), m_solidBrush.Get());

        ComPtr<ID2D1PathGeometry> tri;
        ComPtr<ID2D1GeometrySink> sink;
        if (SUCCEEDED(m_d2dFactory->CreatePathGeometry(&tri)) && SUCCEEDED(tri->Open(&sink))) {
            float tipX = cx + dir * (sz * 0.52f);
            float baseX = cx - dir * (sz * 0.92f);
            sink->BeginFigure({ baseX, centerY - sz }, D2D1_FIGURE_BEGIN_FILLED);
            sink->AddLine({ tipX, centerY });
            sink->AddLine({ baseX, centerY + sz });
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            sink->Close();
            m_d2dContext->FillGeometry(tri.Get(), m_solidBrush.Get());
        }
    };

    drawSideButton(0, prevCx, false);
    drawSideButton(2, nextCx, true);

    // Center Play / Pause button
    {
        bool hot = (m_hoveredBtn == 1);
        bool pressed = (m_pressedBtn == 1);
        float r = playR * (pressed ? 0.92f : (hot ? 1.07f : 1.0f));

        if (hot) {
            m_solidBrush->SetColor(accent);
            m_solidBrush->SetOpacity(0.28f * alpha);
            m_d2dContext->FillEllipse(D2D1::Ellipse({ playCx, centerY }, r * 1.24f, r * 1.24f), m_solidBrush.Get());
        }

        m_solidBrush->SetColor(accent);
        m_solidBrush->SetOpacity((hot ? 0.98f : 0.86f) * alpha);
        m_d2dContext->FillEllipse(D2D1::Ellipse({ playCx, centerY }, r, r), m_solidBrush.Get());

        m_solidBrush->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f));
        m_solidBrush->SetOpacity((hot ? 0.42f : 0.22f) * alpha);
        m_d2dContext->DrawEllipse(D2D1::Ellipse({ playCx, centerY }, r, r), m_solidBrush.Get(), 1.1f);

        // Icon contrast: use dark glyph on very bright accents, white otherwise
        float lum = accent.r * 0.299f + accent.g * 0.587f + accent.b * 0.114f;
        m_solidBrush->SetColor(lum > 0.72f
            ? D2D1::ColorF(0.06f, 0.07f, 0.10f, 1.0f)
            : D2D1::ColorF(0.98f, 0.99f, 1.00f, 1.0f));
        m_solidBrush->SetOpacity(alpha);

        if (isPlaying) {
            float bw = 3.2f * sc;
            float bh = 12.6f * sc;
            float sep = 3.2f * sc;
            D2D1_RECT_F b1 = D2D1::RectF(playCx - sep - bw, centerY - bh * 0.5f, playCx - sep, centerY + bh * 0.5f);
            D2D1_RECT_F b2 = D2D1::RectF(playCx + sep, centerY - bh * 0.5f, playCx + sep + bw, centerY + bh * 0.5f);
            m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(b1, 1.3f * sc, 1.3f * sc), m_solidBrush.Get());
            m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(b2, 1.3f * sc, 1.3f * sc), m_solidBrush.Get());
        } else {
            ComPtr<ID2D1PathGeometry> tri;
            ComPtr<ID2D1GeometrySink> sink;
            if (SUCCEEDED(m_d2dFactory->CreatePathGeometry(&tri)) && SUCCEEDED(tri->Open(&sink))) {
                float sz = 7.2f * sc;
                float ox = 1.4f * sc;
                sink->BeginFigure({ playCx - sz * 0.65f + ox, centerY - sz }, D2D1_FIGURE_BEGIN_FILLED);
                sink->AddLine({ playCx + sz * 0.92f + ox, centerY });
                sink->AddLine({ playCx - sz * 0.65f + ox, centerY + sz });
                sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                sink->Close();
                m_d2dContext->FillGeometry(tri.Get(), m_solidBrush.Get());
            }
        }
    }
}

void DesktopLayerOverlay::drawCosmicTrackPlate(const DesktopLayerRenderParams& p, float cx, float topY,
                                               D2D1_COLOR_F accent, float scale, float alpha) {
    const float sc = std::clamp(scale, 0.60f, 1.40f);
    const bool hasArt = (m_albumArt && p.hasMedia);
    const float cardW = (hasArt ? 396.0f : 336.0f) * sc;
    const float cardH = 112.0f * sc;
    float clampedTop = std::min(topY, m_logH - 96.0f - cardH);
    D2D1_RECT_F card = D2D1::RectF(cx - cardW * 0.5f, clampedTop, cx + cardW * 0.5f, clampedTop + cardH);
    drawCardSurface(card, 18.0f * sc, p.cardStyle, accent, alpha);

    float textLeft = card.left + 16.0f * sc;
    if (hasArt) {
        float artSz = 82.0f * sc;
        D2D1_RECT_F artR = D2D1::RectF(
            card.left + 15.0f * sc,
            card.top + (cardH - artSz) * 0.5f,
            card.left + 15.0f * sc + artSz,
            card.top + (cardH + artSz) * 0.5f);
        ComPtr<ID2D1BitmapBrush> bmpBr;
        if (SUCCEEDED(m_d2dContext->CreateBitmapBrush(m_albumArt.Get(), &bmpBr))) {
            auto bsz = m_albumArt->GetSize();
            D2D1::Matrix3x2F mat =
                D2D1::Matrix3x2F::Scale(artSz / bsz.width, artSz / bsz.height) *
                D2D1::Matrix3x2F::Translation(artR.left, artR.top);
            bmpBr->SetTransform(mat);
            bmpBr->SetOpacity(alpha);
            m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(artR, 11.0f * sc, 11.0f * sc), bmpBr.Get());
        }
        m_solidBrush->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f));
        m_solidBrush->SetOpacity(0.18f * alpha);
        m_d2dContext->DrawRoundedRectangle(D2D1::RoundedRect(artR, 11.0f * sc, 11.0f * sc), m_solidBrush.Get(), 0.9f);
        textLeft = artR.right + 14.0f * sc;
    }

    D2D1_RECT_F info = D2D1::RectF(textLeft, card.top + 9.0f * sc, card.right - 16.0f * sc, card.bottom - 9.0f * sc);
    drawTrackBlock(p, info, accent, sc, alpha);
}

void DesktopLayerOverlay::drawTurntableMode(const DesktopLayerRenderParams& p,
                                            D2D1_COLOR_F primary, float alpha) {
    const float sc = std::clamp(p.scale, 0.60f, 1.40f);
    const float vinylR = 112.0f * sc;
    const float widgetW = p.showTrackInfo ? (560.0f * sc) : (vinylR * 2.35f);
    const float widgetH = 220.0f * sc;

    D2D1_POINT_2F anchor = computeAnchor(p.position, widgetW, widgetH);
    const float left = anchor.x - widgetW * 0.5f;
    const float top  = anchor.y - widgetH * 0.5f;

    D2D1_RECT_F card = D2D1::RectF(left, top, left + widgetW, top + widgetH);
    drawCardSurface(card, 24.0f * sc, p.cardStyle, primary, alpha);

    const float vcx = p.showTrackInfo ? (left + vinylR + 26.0f * sc) : anchor.x;
    const float vcy = anchor.y;

    drawVinylDisc(vcx, vcy, vinylR, m_vinylAngleDeg, primary, alpha);

    if (p.vinylDetails) {
        float songProg = (p.hasMedia && p.durationMs > 0)
            ? std::clamp(static_cast<float>(p.positionMs) / static_cast<float>(p.durationMs), 0.0f, 1.0f)
            : 0.0f;
        drawTonearm(vcx, vcy, vinylR, songProg, m_tonearmEngage, alpha);
    }

    if (p.showTrackInfo) {
        D2D1_RECT_F infoArea = D2D1::RectF(
            vcx + vinylR + 36.0f * sc,
            top + 28.0f * sc,
            card.right - 28.0f * sc,
            card.bottom - 66.0f * sc);
        drawTrackBlock(p, infoArea, primary, sc, alpha);

        if (p.hasMedia) {
            float ctrlCx = (infoArea.left + infoArea.right) * 0.5f;
            float ctrlCy = card.bottom - 38.0f * sc;
            drawMediaControls(ctrlCx, ctrlCy, sc, primary, p.isPlaying, alpha);
        }
    }
}

void DesktopLayerOverlay::drawAlbumSleeveMode(const DesktopLayerRenderParams& p,
                                              D2D1_COLOR_F primary, float alpha) {
    const float sc = std::clamp(p.scale, 0.60f, 1.40f);
    const float coverSz = 230.0f * sc;
    const float peekExtra = p.vinylDetails ? (coverSz * 0.44f) : 0.0f;
    const float infoH = p.showTrackInfo ? (160.0f * sc) : 0.0f;

    const float widgetW = coverSz + peekExtra + 44.0f * sc;
    const float widgetH = coverSz + infoH + 40.0f * sc;

    D2D1_POINT_2F anchor = computeAnchor(p.position, widgetW, widgetH);
    const float left = anchor.x - widgetW * 0.5f;
    const float top  = anchor.y - widgetH * 0.5f;

    if (p.cardStyle != 2) {
        D2D1_RECT_F card = D2D1::RectF(left, top, left + widgetW, top + widgetH);
        drawCardSurface(card, 24.0f * sc, p.cardStyle, primary, alpha);
    }

    const float coverLeft = left + 22.0f * sc;
    const float coverTop  = top + 20.0f * sc;
    D2D1_RECT_F coverRect = D2D1::RectF(coverLeft, coverTop, coverLeft + coverSz, coverTop + coverSz);

    {
        float gx = coverLeft + coverSz * 0.55f;
        float gy = coverTop + coverSz * 0.50f;
        float gr = coverSz * (0.82f + (p.audioReactive ? 0.14f * m_bassSmooth : 0.0f));
        D2D1_GRADIENT_STOP stops[2] = {
            { 0.0f, D2D1::ColorF(primary.r, primary.g, primary.b, 0.36f * alpha) },
            { 1.0f, D2D1::ColorF(primary.r, primary.g, primary.b, 0.0f) }
        };
        ComPtr<ID2D1GradientStopCollection> scCol;
        ComPtr<ID2D1RadialGradientBrush> br;
        if (SUCCEEDED(m_d2dContext->CreateGradientStopCollection(stops, 2, &scCol)) &&
            SUCCEEDED(m_d2dContext->CreateRadialGradientBrush(
                D2D1::RadialGradientBrushProperties({ gx, gy }, { 0.0f, 0.0f }, gr, gr),
                scCol.Get(), &br))) {
            m_d2dContext->FillEllipse(D2D1::Ellipse({ gx, gy }, gr, gr), br.Get());
        }
    }

    if (p.vinylDetails) {
        float vinylR = coverSz * 0.46f;
        float minCx = coverLeft + coverSz * 0.62f;
        float maxCx = coverLeft + coverSz * 0.94f;
        float vcx = minCx + (maxCx - minCx) * m_sleevePeek;
        float vcy = coverTop + coverSz * 0.50f;
        drawVinylDisc(vcx, vcy, vinylR, m_vinylAngleDeg, primary, alpha);
    }

    D2D1_RECT_F shRect = D2D1::RectF(coverRect.left + 4.0f, coverRect.top + 8.0f,
                                     coverRect.right + 4.0f, coverRect.bottom + 10.0f);
    m_solidBrush->SetColor(D2D1::ColorF(0.0f, 0.0f, 0.0f, 1.0f));
    m_solidBrush->SetOpacity(0.45f * alpha);
    m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(shRect, 18.0f * sc, 18.0f * sc), m_solidBrush.Get());

    D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(coverRect, 16.0f * sc, 16.0f * sc);
    if (m_albumArt) {
        ComPtr<ID2D1BitmapBrush> bmpBr;
        if (SUCCEEDED(m_d2dContext->CreateBitmapBrush(m_albumArt.Get(), &bmpBr))) {
            auto bsz = m_albumArt->GetSize();
            D2D1::Matrix3x2F mat =
                D2D1::Matrix3x2F::Scale(coverSz / bsz.width, coverSz / bsz.height) *
                D2D1::Matrix3x2F::Translation(coverRect.left, coverRect.top);
            bmpBr->SetTransform(mat);
            bmpBr->SetOpacity(alpha);
            m_d2dContext->FillRoundedRectangle(rr, bmpBr.Get());
        }
    } else {
        m_solidBrush->SetColor(D2D1::ColorF(0.10f, 0.11f, 0.15f, 1.0f));
        m_solidBrush->SetOpacity(0.92f * alpha);
        m_d2dContext->FillRoundedRectangle(rr, m_solidBrush.Get());
    }

    m_solidBrush->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f));
    m_solidBrush->SetOpacity(0.20f * alpha);
    m_d2dContext->DrawRoundedRectangle(rr, m_solidBrush.Get(), 1.2f);

    if (p.showTrackInfo) {
        D2D1_RECT_F infoArea = D2D1::RectF(
            coverLeft,
            coverRect.bottom + 14.0f * sc,
            left + widgetW - 22.0f * sc,
            top + widgetH - 58.0f * sc);
        drawTrackBlock(p, infoArea, primary, sc, alpha);

        if (p.hasMedia) {
            float ctrlCx = (infoArea.left + infoArea.right) * 0.5f;
            float ctrlCy = top + widgetH - 32.0f * sc;
            drawMediaControls(ctrlCx, ctrlCy, sc, primary, p.isPlaying, alpha);
        }
    }
}

void DesktopLayerOverlay::drawTelemetryWidget(const DesktopLayerRenderParams& p,
                                              D2D1_COLOR_F c1, D2D1_COLOR_F c2, float alpha) {
    if (!p.telemetryEnabled || !m_telValFmt || !m_telLblFmt || alpha < 0.01f) return;

    const float sc = std::clamp(p.telemetryScale, 0.60f, 1.40f);
    const float cardW = 296.0f * sc;
    const float cardH = 114.0f * sc;
    D2D1_POINT_2F anchor = computeTelemetryAnchor(p.telemetryPosition, cardW, cardH);

    D2D1_RECT_F card = D2D1::RectF(
        anchor.x - cardW * 0.5f, anchor.y - cardH * 0.5f,
        anchor.x + cardW * 0.5f, anchor.y + cardH * 0.5f);
    drawCardSurface(card, 18.0f * sc, p.cardStyle, c1, alpha);

    auto drawRing = [&](float cx, float cy, float r, float pct,
                        D2D1_COLOR_F col, const wchar_t* label, const wchar_t* subText) {
        const float strokeW = 5.0f * sc;
        m_solidBrush->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f));
        m_solidBrush->SetOpacity(0.12f * alpha);
        m_d2dContext->DrawEllipse(D2D1::Ellipse({ cx, cy }, r, r), m_solidBrush.Get(), strokeW);

        float frac = std::clamp(pct / 100.0f, 0.0f, 1.0f);
        if (frac >= 0.995f) {
            m_solidBrush->SetColor(col);
            m_solidBrush->SetOpacity(0.95f * alpha);
            m_d2dContext->DrawEllipse(D2D1::Ellipse({ cx, cy }, r, r), m_solidBrush.Get(), strokeW);
        } else if (frac > 0.008f) {
            constexpr float kPi = 3.1415926535f;
            float endAng = -kPi * 0.5f + frac * 2.0f * kPi;
            D2D1_POINT_2F startPt = { cx, cy - r };
            D2D1_POINT_2F endPt   = { cx + std::cos(endAng) * r, cy + std::sin(endAng) * r };

            ComPtr<ID2D1PathGeometry> arcGeo;
            ComPtr<ID2D1GeometrySink> sink;
            if (SUCCEEDED(m_d2dFactory->CreatePathGeometry(&arcGeo)) && SUCCEEDED(arcGeo->Open(&sink))) {
                sink->BeginFigure(startPt, D2D1_FIGURE_BEGIN_HOLLOW);
                sink->AddArc(D2D1::ArcSegment(
                    endPt, D2D1::SizeF(r, r), 0.0f,
                    D2D1_SWEEP_DIRECTION_CLOCKWISE,
                    frac > 0.5f ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL));
                sink->EndFigure(D2D1_FIGURE_END_OPEN);
                sink->Close();

                m_solidBrush->SetColor(col);
                m_solidBrush->SetOpacity(0.95f * alpha);
                m_d2dContext->DrawGeometry(arcGeo.Get(), m_solidBrush.Get(), strokeW, m_roundStroke.Get());
            }
        }

        D2D1_MATRIX_3X2_F prev;
        m_d2dContext->GetTransform(&prev);
        m_d2dContext->SetTransform(D2D1::Matrix3x2F::Scale(sc, sc) * D2D1::Matrix3x2F::Translation(cx, cy) * prev);

        wchar_t pctBuf[16] = {};
        std::swprintf(pctBuf, ARRAYSIZE(pctBuf), L"%d%%", static_cast<int>(std::round(pct)));
        m_solidBrush->SetColor(D2D1::ColorF(0.96f, 0.97f, 1.0f, 1.0f));
        m_solidBrush->SetOpacity(alpha);
        m_d2dContext->DrawTextW(pctBuf, static_cast<UINT32>(std::wcslen(pctBuf)),
                                m_telValFmt.Get(), D2D1::RectF(-34.0f, -14.0f, 34.0f, 14.0f), m_solidBrush.Get());

        m_solidBrush->SetColor(D2D1::ColorF(0.68f, 0.72f, 0.80f, 1.0f));
        m_solidBrush->SetOpacity(0.90f * alpha);
        m_d2dContext->DrawTextW(label, static_cast<UINT32>(std::wcslen(label)),
                                m_telLblFmt.Get(), D2D1::RectF(-42.0f, 29.0f, 42.0f, 46.0f), m_solidBrush.Get());
        if (subText && subText[0]) {
            m_solidBrush->SetOpacity(0.62f * alpha);
            m_d2dContext->DrawTextW(subText, static_cast<UINT32>(std::wcslen(subText)),
                                    m_telLblFmt.Get(), D2D1::RectF(-46.0f, 41.0f, 46.0f, 56.0f), m_solidBrush.Get());
        }
        m_d2dContext->SetTransform(prev);
    };

    const float ringR = 27.0f * sc;
    const float ringY = card.top + 45.0f * sc;
    const float spacing = cardW / 3.0f;

    wchar_t ramSub[24] = {};
    if (p.telemetry.ramTotalGb > 0.1f) {
        std::swprintf(ramSub, ARRAYSIZE(ramSub), L"%.1fG", p.telemetry.ramUsedGb);
    }

    drawRing(card.left + spacing * 0.5f, ringY, ringR, m_cpuSmooth, c1, L"CPU", nullptr);
    drawRing(card.left + spacing * 1.5f, ringY, ringR, m_ramSmooth, c2, L"RAM", ramSub);
    drawRing(card.left + spacing * 2.5f, ringY, ringR, m_gpuSmooth,
             D2D1::ColorF(0.24f, 0.90f, 0.62f, 1.0f), L"GPU", p.telemetry.hasGpu ? nullptr : L"N/A");
}

void DesktopLayerOverlay::render(const DesktopLayerRenderParams& p) {
    if (!m_hwnd || !m_d2dContext || !m_swapChain) return;

    const float dt = std::clamp(p.dt, 0.0005f, 0.05f);

    // Only switch to Live Lyrics when synced lines are actually ready; otherwise run the Desktop Layer
    const bool hasPlayableLyrics =
        p.hasMedia &&
        !p.lyrics.isLoading &&
        p.lyrics.valid &&
        !p.lyrics.lines.empty();
    const bool showLiveLyrics = p.liveLyricsMode && hasPlayableLyrics;

    const bool hasMediaLayer = p.hasMedia && (showLiveLyrics || p.mode != DesktopMode::Off);
    const bool hasAnyContent = hasMediaLayer || p.clockEnabled || p.telemetryEnabled;
    const bool enabled = hasAnyContent && !p.forceHide;
    const float targetVis = enabled ? 1.0f : 0.0f;

    m_visAlpha = expSmooth(m_visAlpha, targetVis, (targetVis > m_visAlpha) ? 7.0f : 5.5f, dt);

    if (m_visAlpha < 0.005f) {
        m_visAlpha = 0.0f;
        m_controlsActive = false;
        m_hoveredBtn = -1;
        m_pressedBtn = -1;
        updateClickThrough(true);
        if (m_visible) {
            ShowWindow(m_hwnd, SW_HIDE);
            m_visible = false;
        }
        return;
    }

    HWND curOwner = GetWindow(m_hwnd, GW_OWNER);
    if (!curOwner || !IsWindow(curOwner)) {
        HWND host = findDesktopHost();
        if (host) {
            SetWindowLongPtrW(m_hwnd, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(host));
        }
    }

    if (!m_visible) {
        ShowWindow(m_hwnd, SW_SHOWNOACTIVATE);
        SetWindowPos(m_hwnd, HWND_BOTTOM, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        m_visible = true;
    }

    // Poll hover against last frame's control rects so hover feedback renders on this frame
    pollMediaControlsHover();
    m_controlsActive = false;

    const float targetVel = (p.hasMedia && p.isPlaying) ? 140.0f : 0.0f;
    m_vinylAngularVel = expSmooth(m_vinylAngularVel, targetVel, (targetVel > m_vinylAngularVel) ? 4.0f : 2.5f, dt);
    m_vinylAngleDeg = std::fmod(m_vinylAngleDeg + m_vinylAngularVel * dt, 360.0f);

    m_tonearmEngage = expSmooth(m_tonearmEngage, (p.hasMedia && p.isPlaying) ? 1.0f : 0.0f, 5.5f, dt);
    m_sleevePeek    = expSmooth(m_sleevePeek,    (p.hasMedia && p.isPlaying) ? 1.0f : 0.28f, 5.0f, dt);

    m_cpuSmooth = expSmooth(m_cpuSmooth, p.telemetry.cpuPct, 6.0f, dt);
    m_ramSmooth = expSmooth(m_ramSmooth, p.telemetry.ramPct, 6.0f, dt);
    m_gpuSmooth = expSmooth(m_gpuSmooth, p.telemetry.gpuPct, 6.0f, dt);

    float rawBass   = p.audioReactive ? std::max(0.0f, p.bass)   : 0.0f;
    float rawEnergy = p.audioReactive ? std::max(0.0f, p.energy) : 0.0f;
    float rawSignal = std::max(rawBass, rawEnergy);

    if (rawSignal > m_audioPeak) {
        m_audioPeak = expSmooth(m_audioPeak, rawSignal, 14.0f, dt);
    } else {
        m_audioPeak = std::max(0.06f, expSmooth(m_audioPeak, rawSignal, 0.85f, dt));
    }

    float normBass   = (rawBass   > 0.004f) ? std::clamp(rawBass   / m_audioPeak, 0.0f, 1.0f) : 0.0f;
    float normEnergy = (rawEnergy > 0.004f) ? std::clamp(rawEnergy / m_audioPeak, 0.0f, 1.0f) : 0.0f;

    m_bassSmooth   = expSmooth(m_bassSmooth,   normBass,   (normBass   > m_bassSmooth)   ? 24.0f : 7.5f, dt);
    m_energySmooth = expSmooth(m_energySmooth, normEnergy, (normEnergy > m_energySmooth) ? 18.0f : 6.0f, dt);

    m_particleDrift += dt * (0.85f + (p.audioReactive ? (4.5f * m_bassSmooth + 1.8f * m_energySmooth) : 0.0f));

    bool bassOnset = (normBass - m_prevBassNorm) > 0.24f && normBass > 0.48f;
    m_prevBassNorm = normBass;
    if (p.audioReactive && (p.beat > 0.32f || bassOnset) && m_beatShockwave < 0.35f) {
        m_beatShockwave = 1.0f;
    } else {
        m_beatShockwave = std::max(0.0f, m_beatShockwave - dt * 2.2f);
    }

    D2D1_COLOR_F tgt1, tgt2, tgt3;
    resolvePalette(p, tgt1, tgt2, tgt3);
    m_smoothPrimary   = smoothColor(m_smoothPrimary,   tgt1, 3.2f, dt);
    m_smoothSecondary = smoothColor(m_smoothSecondary, tgt2, 3.2f, dt);
    m_smoothTertiary  = smoothColor(m_smoothTertiary,  tgt3, 3.2f, dt);

    const float masterAlpha = std::clamp(p.opacity * m_visAlpha, 0.0f, 1.0f);

    auto drawDesktopClock = [&]() {
        if (!p.clockEnabled) return;
        D2D1_POINT_2F ca = computeClockAnchor(p.clockPosition);
        ClockRenderParams cp;
        cp.style       = p.clockStyle;
        cp.cx          = ca.x;
        cp.cy          = ca.y;
        cp.scale       = p.clockScale;
        cp.alpha       = masterAlpha;
        cp.use24Hour   = p.clock24Hour;
        cp.showSeconds = p.clockShowSeconds;
        cp.showDate    = p.clockShowDate;
        cp.primary     = m_smoothPrimary;
        cp.secondary   = m_smoothSecondary;
        cp.animTime    = p.animTime;
        m_clock.draw(cp);
    };

    if (!p.hasMedia) {
        m_d2dContext->BeginDraw();
        m_d2dContext->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));
        drawDesktopClock();
        drawTelemetryWidget(p, m_smoothPrimary, m_smoothSecondary, masterAlpha);
        m_d2dContext->EndDraw();
        m_swapChain->Present(0, 0);
        updateClickThrough(true);
        return;
    }

    if (showLiveLyrics) {
        const float lyricsAlpha = std::clamp(p.liveLyricsOpacity * m_visAlpha, 0.0f, 1.0f);

        m_d2dContext->BeginDraw();
        m_d2dContext->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));

        LiveLyricsRenderParams llp;
        llp.style       = p.liveLyricsStyle;
        llp.colorTheme  = p.liveLyricsColorTheme;
        llp.logW        = m_logW;
        llp.logH        = m_logH;
        llp.scale       = p.liveLyricsScale;
        llp.alpha       = lyricsAlpha;
        llp.backdrop    = p.liveLyricsBackdrop;
        llp.primary     = m_smoothPrimary;
        llp.secondary   = m_smoothSecondary;
        llp.hasMedia    = p.hasMedia;
        llp.isPlaying   = p.isPlaying;
        llp.trackTitle  = p.title;
        llp.trackArtist = p.artist;
        llp.positionMs  = p.positionMs;
        llp.offsetMs    = p.liveLyricsOffsetMs;
        llp.bass        = m_bassSmooth;
        llp.energy      = m_energySmooth;
        llp.beat        = m_beatShockwave;
        llp.animTime    = p.animTime;
        llp.dt          = dt;
        m_liveLyrics.render(llp, p.lyrics);

        m_d2dContext->EndDraw();
        m_swapChain->Present(0, 0);
        updateClickThrough(true);
        return;
    }

    const bool isCosmicMode = (p.mode == DesktopMode::EventHorizon ||
                               p.mode == DesktopMode::SolarEclipse ||
                               p.mode == DesktopMode::CelestialOrrery);

    if (isCosmicMode) {
        const float sc = std::clamp(p.scale, 0.60f, 1.40f);
        D2D1_POINT_2F anchor = computeAnchor(p.position, 440.0f * sc, 420.0f * sc);
        float cy = anchor.y - (p.showTrackInfo ? (36.0f * sc) : 0.0f);

        renderCosmicShaderPass(p, m_smoothPrimary, m_smoothSecondary, m_smoothTertiary,
                               anchor.x, cy, masterAlpha);

        if (p.showTrackInfo || p.clockEnabled || p.telemetryEnabled) {
            m_d2dContext->BeginDraw();
            drawDesktopClock();
            drawTelemetryWidget(p, m_smoothPrimary, m_smoothSecondary, masterAlpha);
            if (p.showTrackInfo) {
                float plateY = (p.mode == DesktopMode::CelestialOrrery)
                    ? (m_logH - 210.0f)
                    : (cy + 190.0f * sc);
                drawCosmicTrackPlate(p, anchor.x, plateY, m_smoothPrimary, sc, masterAlpha);
            }
            m_d2dContext->EndDraw();
        }
    } else {
        m_d2dContext->BeginDraw();
        m_d2dContext->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));

        if (p.mode == DesktopMode::AmbientAura) {
            drawAmbientAura(p, m_smoothPrimary, m_smoothSecondary, m_smoothTertiary, masterAlpha);
        }

        if (p.showParticles && p.mode != DesktopMode::Off) {
            drawParticles(m_smoothPrimary, m_smoothSecondary, m_smoothTertiary,
                          p.animTime, masterAlpha, p.audioReactive);
        }

        if (p.mode == DesktopMode::Turntable) {
            drawTurntableMode(p, m_smoothPrimary, masterAlpha);
        } else if (p.mode == DesktopMode::AlbumSleeve) {
            drawAlbumSleeveMode(p, m_smoothPrimary, masterAlpha);
        }

        drawDesktopClock();
        drawTelemetryWidget(p, m_smoothPrimary, m_smoothSecondary, masterAlpha);

        m_d2dContext->EndDraw();
    }

    if (!m_controlsActive) {
        updateClickThrough(true);
    }

    m_swapChain->Present(0, 0);
}

void DesktopLayerOverlay::shutdown() {
    m_liveLyrics.shutdown();
    m_clock.shutdown();
    if (m_hwnd) {
        DestroyWindow(m_hwnd);
        m_hwnd = nullptr;
    }
    m_albumArt.Reset();
    m_dcompVisual.Reset();
    m_dcompTarget.Reset();
    m_dcompDevice.Reset();
    m_wicFactory.Reset();
    m_telLblFmt.Reset();
    m_telValFmt.Reset();
    m_metaRightFmt.Reset();
    m_metaFmt.Reset();
    m_artistFmt.Reset();
    m_titleFmt.Reset();
    m_dwrite.Reset();
    m_roundStroke.Reset();
    m_solidBrush.Reset();
    m_d2dTarget.Reset();
    m_d2dContext.Reset();
    m_d2dDevice.Reset();
    m_d2dFactory.Reset();
    m_cosmicCB.Reset();
    m_celestialOrreryPS.Reset();
    m_solarEclipsePS.Reset();
    m_eventHorizonPS.Reset();
    m_fullscreenVS.Reset();
    m_rtv.Reset();
    m_d3dContext.Reset();
    m_d3dDevice.Reset();
    m_swapChain.Reset();
    m_dxgiDevice.Reset();
    m_visible = false;
}