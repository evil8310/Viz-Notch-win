#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "live_lyrics.hpp"
#include <algorithm>
#include <cmath>
#include <cwctype>

using Microsoft::WRL::ComPtr;

namespace {
    constexpr float kPi = 3.1415926535f;

    template <typename T>
    T clampSafe(T val, T lo, T hi) {
        if (hi < lo) return lo;
        return std::clamp(val, lo, hi);
    }

    struct Vec3 {
        float x = 0.0f;
        float y = 0.0f;
        float z = 0.0f;
    };

    struct DriftSplitLine {
        std::wstring leftItalic;
        std::wstring leftRegular;
        std::wstring rightRegular;
        std::wstring rightBold;
        bool valid = false;
    };

    // Normalized [-1..1] real constellation templates + edge pairs
    struct StarPointNorm {
        float x;
        float y;
    };

    struct StarEdgeIdx {
        int a;
        int b;
    };

    struct ConstellationTemplate {
        const wchar_t* name;
        const StarPointNorm* stars;
        int starCount;
        const StarEdgeIdx* edges;
        int edgeCount;
    };

    // 1. Orion (shoulder/knee/belt/sword)
    constexpr StarPointNorm kOrionStars[] = {
        { -0.45f, -0.68f }, // 0: Betelgeuse
        {  0.42f, -0.62f }, // 1: Bellatrix
        { -0.16f, -0.06f }, // 2: Alnitak (belt)
        {  0.00f,  0.00f }, // 3: Alnilam (belt center)
        {  0.16f,  0.06f }, // 4: Mintaka (belt)
        { -0.52f,  0.72f }, // 5: Rigel
        {  0.48f,  0.66f }  // 6: Saiph
    };
    constexpr StarEdgeIdx kOrionEdges[] = {
        { 0, 1 }, { 0, 2 }, { 1, 4 }, { 2, 3 }, { 3, 4 }, { 2, 5 }, { 4, 6 }, { 5, 6 }
    };

    // 2. Ursa Major / Big Dipper (bowl + curved handle)
    constexpr StarPointNorm kBigDipperStars[] = {
        { -0.82f, -0.34f }, // 0: Dubhe
        { -0.86f,  0.28f }, // 1: Merak
        { -0.34f,  0.34f }, // 2: Phecda
        { -0.28f, -0.24f }, // 3: Megrez
        {  0.14f, -0.14f }, // 4: Alioth
        {  0.52f,  0.06f }, // 5: Mizar
        {  0.90f,  0.42f }  // 6: Alkaid
    };
    constexpr StarEdgeIdx kBigDipperEdges[] = {
        { 0, 1 }, { 1, 2 }, { 2, 3 }, { 3, 0 }, { 3, 4 }, { 4, 5 }, { 5, 6 }
    };

    // 3. Cassiopeia (5-star W / M)
    constexpr StarPointNorm kCassStars[] = {
        { -0.85f, -0.42f }, // 0: Caph
        { -0.42f,  0.38f }, // 1: Schedar
        {  0.00f, -0.22f }, // 2: Gamma Cas
        {  0.44f,  0.42f }, // 3: Ruchbah
        {  0.86f, -0.34f }  // 4: Segin
    };
    constexpr StarEdgeIdx kCassEdges[] = {
        { 0, 1 }, { 1, 2 }, { 2, 3 }, { 3, 4 }
    };

    // 4. Cygnus / Northern Cross
    constexpr StarPointNorm kCygnusStars[] = {
        {  0.00f, -0.84f }, // 0: Deneb
        {  0.00f, -0.10f }, // 1: Sadr
        {  0.00f,  0.84f }, // 2: Albireo
        { -0.78f,  0.08f }, // 3: Gienah
        {  0.78f, -0.22f }  // 4: Delta Cygni
    };
    constexpr StarEdgeIdx kCygnusEdges[] = {
        { 0, 1 }, { 1, 2 }, { 3, 1 }, { 1, 4 }
    };

    // 5. Leo (Sickle + body/tail)
    constexpr StarPointNorm kLeoStars[] = {
        { -0.76f,  0.46f }, // 0: Regulus
        { -0.24f,  0.22f }, // 1: Algieba
        { -0.14f, -0.22f }, // 2: Adhafera
        { -0.32f, -0.62f }, // 3: Rasalas
        {  0.34f,  0.04f }, // 4: Zosma
        {  0.86f,  0.28f }  // 5: Denebola
    };
    constexpr StarEdgeIdx kLeoEdges[] = {
        { 0, 1 }, { 1, 2 }, { 2, 3 }, { 1, 4 }, { 4, 5 }
    };

    // 6. Lyra (Vega + parallelogram)
    constexpr StarPointNorm kLyraStars[] = {
        { -0.74f, -0.58f }, // 0: Vega
        {  0.22f, -0.24f }, // 1: Epsilon
        {  0.14f,  0.28f }, // 2: Zeta
        {  0.74f, -0.12f }, // 3: Sheliak
        {  0.66f,  0.44f }  // 4: Sulafat
    };
    constexpr StarEdgeIdx kLyraEdges[] = {
        { 0, 1 }, { 1, 2 }, { 1, 3 }, { 2, 4 }, { 3, 4 }
    };

    // 7. Scorpius (head/claws + Antares + sweeping tail to Shaula)
    constexpr StarPointNorm kScorpiusStars[] = {
        { -0.78f, -0.56f }, // 0: Graffias
        { -0.56f, -0.68f }, // 1: Dschubba
        { -0.44f, -0.18f }, // 2: Antares
        { -0.12f,  0.28f }, // 3: Tau Sco
        {  0.28f,  0.56f }, // 4: Epsilon Sco
        {  0.66f,  0.22f }, // 5: Sargas
        {  0.84f, -0.34f }  // 6: Shaula
    };
    constexpr StarEdgeIdx kScorpiusEdges[] = {
        { 0, 1 }, { 1, 2 }, { 2, 3 }, { 3, 4 }, { 4, 5 }, { 5, 6 }
    };

    constexpr ConstellationTemplate kConstellations[] = {
        { L"Orion",        kOrionStars,     7, kOrionEdges,     8 },
        { L"Ursa Major",   kBigDipperStars, 7, kBigDipperEdges, 7 },
        { L"Cassiopeia",   kCassStars,      5, kCassEdges,      4 },
        { L"Cygnus",       kCygnusStars,    5, kCygnusEdges,    4 },
        { L"Leo",          kLeoStars,       6, kLeoEdges,       5 },
        { L"Lyra",         kLyraStars,      5, kLyraEdges,      5 },
        { L"Scorpius",     kScorpiusStars,  7, kScorpiusEdges,  6 }
    };
    constexpr int kConstellationCount = sizeof(kConstellations) / sizeof(kConstellations[0]);

    float expSmooth(float cur, float tgt, float rate, float dt) {
        float k = 1.0f - std::exp(-rate * clampSafe(dt, 0.0005f, 0.05f));
        return cur + (tgt - cur) * k;
    }

    float smoothstep01(float x) {
        x = clampSafe(x, 0.0f, 1.0f);
        return x * x * (3.0f - 2.0f * x);
    }

    D2D1_COLOR_F lerpColor(D2D1_COLOR_F a, D2D1_COLOR_F b, float t) {
        t = clampSafe(t, 0.0f, 1.0f);
        return D2D1::ColorF(
            a.r + (b.r - a.r) * t,
            a.g + (b.g - a.g) * t,
            a.b + (b.b - a.b) * t,
            1.0f);
    }

    float hashInt01(int seed) {
        uint32_t x = static_cast<uint32_t>(seed) * 747796405u + 2891336453u;
        x = ((x >> ((x >> 28u) + 4u)) ^ x) * 277803737u;
        x = (x >> 22u) ^ x;
        return static_cast<float>(x & 0x00FFFFFFu) / 16777216.0f;
    }

    std::wstring toLowerWide(const std::wstring& s) {
        std::wstring out = s;
        for (wchar_t& c : out) c = static_cast<wchar_t>(std::towlower(c));
        return out;
    }

    bool isMinorWord(const std::wstring& word) {
        std::wstring w = toLowerWide(word);
        static const wchar_t* kMinor[] = {
            L"a", L"an", L"the", L"in", L"on", L"at", L"to", L"of", L"for",
            L"and", L"or", L"but", L"is", L"am", L"are", L"be", L"my", L"me",
            L"it", L"so", L"if", L"by", L"as", L"up", L"we", L"us", L"no", L"oh"
        };
        for (const wchar_t* m : kMinor) {
            if (w == m) return true;
        }
        return w.size() <= 2;
    }

    bool isBigImpactWord(const std::wstring& word) {
        return !isMinorWord(word) && word.size() >= 5;
    }

    const wchar_t* matchContextEmoji(const std::wstring& word) {
        std::wstring w = toLowerWide(word);
        if (w.find(L"fire") != std::wstring::npos || w.find(L"burn") != std::wstring::npos ||
            w.find(L"flame") != std::wstring::npos) return L"\xD83D\xDD25";
        if (w.find(L"heart") != std::wstring::npos || w.find(L"love") != std::wstring::npos)
            return L"\x2764\xFE0F";
        if (w.find(L"night") != std::wstring::npos || w.find(L"moon") != std::wstring::npos ||
            w.find(L"midnight") != std::wstring::npos || w.find(L"dark") != std::wstring::npos)
            return L"\xD83C\xDF19";
        if (w.find(L"star") != std::wstring::npos || w.find(L"light") != std::wstring::npos ||
            w.find(L"shine") != std::wstring::npos || w.find(L"sun") != std::wstring::npos)
            return L"\x2728";
        if (w.find(L"rain") != std::wstring::npos || w.find(L"tear") != std::wstring::npos ||
            w.find(L"cry") != std::wstring::npos) return L"\xD83D\xDCA7";
        if (w.find(L"dream") != std::wstring::npos || w.find(L"sky") != std::wstring::npos ||
            w.find(L"fly") != std::wstring::npos) return L"\xD83D\xDCAB";
        if (w.find(L"music") != std::wstring::npos || w.find(L"song") != std::wstring::npos ||
            w.find(L"dance") != std::wstring::npos) return L"\xD83C\xDFB6";
        if (w.find(L"cold") != std::wstring::npos || w.find(L"ice") != std::wstring::npos ||
            w.find(L"snow") != std::wstring::npos) return L"\x2744\xFE0F";
        return nullptr;
    }

    void centerFormat(IDWriteTextFormat* fmt) {
        if (!fmt) return;
        fmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    }

    void leadingFormat(IDWriteTextFormat* fmt) {
        if (!fmt) return;
        fmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    }

    float measureTextWidth(IDWriteFactory* dwrite, IDWriteTextFormat* fmt, const std::wstring& txt) {
        if (!dwrite || !fmt || txt.empty()) return 0.0f;
        ComPtr<IDWriteTextLayout> layout;
        if (SUCCEEDED(dwrite->CreateTextLayout(
                txt.c_str(), static_cast<UINT32>(txt.size()), fmt, 2400.0f, 200.0f, &layout))) {
            DWRITE_TEXT_METRICS m = {};
            if (SUCCEEDED(layout->GetMetrics(&m))) {
                return m.widthIncludingTrailingWhitespace;
            }
        }
        return static_cast<float>(txt.size()) * 16.0f;
    }

    DriftSplitLine buildDriftSplit(const LyricLine& line) {
        DriftSplitLine dl;
        const size_t n = line.words.size();
        if (n == 0) return dl;

        dl.valid = true;
        if (n == 1) {
            dl.rightBold = line.words[0].text;
            return dl;
        }
        if (n == 2) {
            dl.leftItalic = line.words[0].text;
            dl.rightBold = line.words[1].text;
            return dl;
        }

        size_t split = (n + 1) / 2;
        dl.leftItalic = line.words[0].text;
        for (size_t i = 1; i < split; ++i) {
            if (!dl.leftRegular.empty()) dl.leftRegular += L" ";
            dl.leftRegular += line.words[i].text;
        }
        for (size_t i = split; i < n; ++i) {
            if (i + 1 == n) {
                dl.rightBold = line.words[i].text;
            } else {
                if (!dl.rightRegular.empty()) dl.rightRegular += L" ";
                dl.rightRegular += line.words[i].text;
            }
        }
        return dl;
    }

    constexpr float kDriftZSpacing = 440.0f;

    Vec3 driftWaypoint(int idx) {
        float fi = static_cast<float>(idx);
        float rx = (hashInt01(idx * 37 + 13) - 0.5f) * 260.0f;
        float ry = (hashInt01(idx * 71 + 29) - 0.5f) * 160.0f;
        float x = std::sin(fi * 1.18f + 0.35f) * 420.0f + rx;
        float y = -std::sin(fi * 0.92f + 0.65f) * 185.0f + ry;
        float z = fi * kDriftZSpacing;
        return { x, y, z };
    }

    Vec3 evalDriftWorld(float s) {
        int i1 = static_cast<int>(std::floor(s));
        float t = s - static_cast<float>(i1);
        float t2 = t * t;
        float t3 = t2 * t;

        Vec3 p0 = driftWaypoint(i1 - 1);
        Vec3 p1 = driftWaypoint(i1);
        Vec3 p2 = driftWaypoint(i1 + 1);
        Vec3 p3 = driftWaypoint(i1 + 2);

        auto cr = [&](float a, float b, float c, float d) {
            return 0.5f * ((2.0f * b) +
                           (-a + c) * t +
                           (2.0f * a - 5.0f * b + 4.0f * c - d) * t2 +
                           (-a + 3.0f * b - 3.0f * c + d) * t3);
        };
        return { cr(p0.x, p1.x, p2.x, p3.x),
                 cr(p0.y, p1.y, p2.y, p3.y),
                 cr(p0.z, p1.z, p2.z, p3.z) };
    }

    float cross2D(D2D1_POINT_2F o, D2D1_POINT_2F a, D2D1_POINT_2F b) {
        return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x);
    }

    bool segmentsIntersect(D2D1_POINT_2F a, D2D1_POINT_2F b, D2D1_POINT_2F c, D2D1_POINT_2F d) {
        float d1 = cross2D(c, d, a);
        float d2 = cross2D(c, d, b);
        float d3 = cross2D(a, b, c);
        float d4 = cross2D(a, b, d);
        if (((d1 > 0.0f && d2 < 0.0f) || (d1 < 0.0f && d2 > 0.0f)) &&
            ((d3 > 0.0f && d4 < 0.0f) || (d3 < 0.0f && d4 > 0.0f))) {
            return true;
        }
        return false;
    }

    float pointToSegmentDist(D2D1_POINT_2F p, D2D1_POINT_2F a, D2D1_POINT_2F b) {
        float vx = b.x - a.x;
        float vy = b.y - a.y;
        float lenSq = vx * vx + vy * vy;
        if (lenSq < 1e-4f) {
            return std::hypot(p.x - a.x, p.y - a.y);
        }
        float t = clampSafe(((p.x - a.x) * vx + (p.y - a.y) * vy) / lenSq, 0.0f, 1.0f);
        float projX = a.x + t * vx;
        float projY = a.y + t * vy;
        return std::hypot(p.x - projX, p.y - projY);
    }

    bool segmentHitsRect(D2D1_POINT_2F a, D2D1_POINT_2F b, float rcx, float rcy, float hw, float hh) {
        for (int i = 1; i <= 9; ++i) {
            float t = static_cast<float>(i) / 10.0f;
            float px = a.x + (b.x - a.x) * t;
            float py = a.y + (b.y - a.y) * t;
            if (std::fabs(px - rcx) < hw && std::fabs(py - rcy) < hh) return true;
        }
        return false;
    }

    bool boxesOverlap(float ax, float ay, float ahw, float ahh,
                      float bx, float by, float bhw, float bhh) {
        return std::fabs(ax - bx) < (ahw + bhw) && std::fabs(ay - by) < (ahh + bhh);
    }
}

const wchar_t* LiveLyricsRenderer::styleName(int index) {
    switch (index) {
    case 1: return L"Drift";
    case 2: return L"Editorial";
    case 3: return L"Matrix";
    case 4: return L"Constellation";
    default: return L"Node";
    }
}

const wchar_t* LiveLyricsRenderer::colorThemeName(int index) {
    switch (index) {
    case 1: return L"Album Art";
    case 2: return L"Celestial Gold";
    case 3: return L"Midnight Ice";
    case 4: return L"Nebula Rose";
    case 5: return L"Emerald Aurora";
    case 6: return L"Solar Ember";
    case 7: return L"Amethyst Void";
    default: return L"Signature";
    }
}

LiveLyricsRenderer::LyricsPalette LiveLyricsRenderer::resolvePalette(const LiveLyricsRenderParams& p) const {
    LyricsPalette pal{};
    const D2D1_COLOR_F white = D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f);

    switch (p.colorTheme) {
    case 1: // Album Art
        pal.starBloom  = lerpColor(p.primary, white, 0.20f);
        pal.starCore   = lerpColor(p.secondary, white, 0.78f);
        pal.starAccent = lerpColor(p.primary, white, 0.32f);
        pal.lineGlow   = p.primary;
        pal.lineCore   = lerpColor(p.secondary, white, 0.62f);
        pal.heroText   = (p.style == LiveLyricsStyle::Constellation)
                             ? lerpColor(p.primary, white, 0.30f)
                             : lerpColor(p.secondary, white, 0.85f);
        pal.mutedText  = lerpColor(p.secondary, D2D1::ColorF(0.76f, 0.78f, 0.84f, 1.0f), 0.65f);
        return pal;

    case 2: // Celestial Gold
        pal.starBloom  = D2D1::ColorF(0.98f, 0.80f, 0.46f, 1.0f);
        pal.starCore   = D2D1::ColorF(1.00f, 0.98f, 0.92f, 1.0f);
        pal.starAccent = D2D1::ColorF(0.95f, 0.78f, 0.48f, 1.0f);
        pal.lineGlow   = D2D1::ColorF(0.92f, 0.72f, 0.36f, 1.0f);
        pal.lineCore   = D2D1::ColorF(1.00f, 0.95f, 0.82f, 1.0f);
        pal.heroText   = D2D1::ColorF(1.00f, 0.96f, 0.86f, 1.0f);
        pal.mutedText  = D2D1::ColorF(0.80f, 0.75f, 0.66f, 1.0f);
        return pal;

    case 3: // Midnight Ice
        pal.starBloom  = D2D1::ColorF(0.36f, 0.64f, 1.00f, 1.0f);
        pal.starCore   = D2D1::ColorF(0.96f, 0.99f, 1.00f, 1.0f);
        pal.starAccent = D2D1::ColorF(0.48f, 0.78f, 1.00f, 1.0f);
        pal.lineGlow   = D2D1::ColorF(0.28f, 0.56f, 0.98f, 1.0f);
        pal.lineCore   = D2D1::ColorF(0.82f, 0.93f, 1.00f, 1.0f);
        pal.heroText   = D2D1::ColorF(0.60f, 0.82f, 1.00f, 1.0f);
        pal.mutedText  = D2D1::ColorF(0.72f, 0.82f, 0.94f, 1.0f);
        return pal;

    case 4: // Nebula Rose
        pal.starBloom  = D2D1::ColorF(0.98f, 0.48f, 0.72f, 1.0f);
        pal.starCore   = D2D1::ColorF(1.00f, 0.95f, 0.97f, 1.0f);
        pal.starAccent = D2D1::ColorF(0.98f, 0.64f, 0.80f, 1.0f);
        pal.lineGlow   = D2D1::ColorF(0.90f, 0.36f, 0.64f, 1.0f);
        pal.lineCore   = D2D1::ColorF(1.00f, 0.84f, 0.90f, 1.0f);
        pal.heroText   = D2D1::ColorF(1.00f, 0.78f, 0.88f, 1.0f);
        pal.mutedText  = D2D1::ColorF(0.84f, 0.74f, 0.79f, 1.0f);
        return pal;

    case 5: // Emerald Aurora
        pal.starBloom  = D2D1::ColorF(0.18f, 0.92f, 0.64f, 1.0f);
        pal.starCore   = D2D1::ColorF(0.94f, 1.00f, 0.97f, 1.0f);
        pal.starAccent = D2D1::ColorF(0.30f, 0.94f, 0.76f, 1.0f);
        pal.lineGlow   = D2D1::ColorF(0.12f, 0.76f, 0.58f, 1.0f);
        pal.lineCore   = D2D1::ColorF(0.76f, 0.98f, 0.90f, 1.0f);
        pal.heroText   = D2D1::ColorF(0.46f, 0.98f, 0.80f, 1.0f);
        pal.mutedText  = D2D1::ColorF(0.68f, 0.84f, 0.80f, 1.0f);
        return pal;

    case 6: // Solar Ember
        pal.starBloom  = D2D1::ColorF(1.00f, 0.48f, 0.20f, 1.0f);
        pal.starCore   = D2D1::ColorF(1.00f, 0.96f, 0.88f, 1.0f);
        pal.starAccent = D2D1::ColorF(1.00f, 0.66f, 0.32f, 1.0f);
        pal.lineGlow   = D2D1::ColorF(0.94f, 0.38f, 0.14f, 1.0f);
        pal.lineCore   = D2D1::ColorF(1.00f, 0.86f, 0.70f, 1.0f);
        pal.heroText   = D2D1::ColorF(1.00f, 0.74f, 0.46f, 1.0f);
        pal.mutedText  = D2D1::ColorF(0.84f, 0.72f, 0.64f, 1.0f);
        return pal;

    case 7: // Amethyst Void
        pal.starBloom  = D2D1::ColorF(0.64f, 0.38f, 1.00f, 1.0f);
        pal.starCore   = D2D1::ColorF(0.97f, 0.95f, 1.00f, 1.0f);
        pal.starAccent = D2D1::ColorF(0.76f, 0.58f, 1.00f, 1.0f);
        pal.lineGlow   = D2D1::ColorF(0.54f, 0.28f, 0.94f, 1.0f);
        pal.lineCore   = D2D1::ColorF(0.88f, 0.82f, 1.00f, 1.0f);
        pal.heroText   = D2D1::ColorF(0.82f, 0.68f, 1.00f, 1.0f);
        pal.mutedText  = D2D1::ColorF(0.76f, 0.73f, 0.86f, 1.0f);
        return pal;

    default: // 0 = Signature per-style authentic palette
        if (p.style == LiveLyricsStyle::Constellation) {
            pal.starBloom  = D2D1::ColorF(0.45f, 0.62f, 1.00f, 1.0f);
            pal.starCore   = D2D1::ColorF(1.00f, 1.00f, 1.00f, 1.0f);
            pal.starAccent = D2D1::ColorF(0.76f, 0.86f, 1.00f, 1.0f);
            pal.lineGlow   = D2D1::ColorF(0.45f, 0.62f, 1.00f, 1.0f);
            pal.lineCore   = D2D1::ColorF(0.76f, 0.86f, 1.00f, 1.0f);
            pal.heroText   = D2D1::ColorF(0.45f, 0.62f, 1.00f, 1.0f);
            pal.mutedText  = D2D1::ColorF(0.76f, 0.86f, 1.00f, 1.0f);
        } else if (p.style == LiveLyricsStyle::Drift) {
            pal.starBloom  = D2D1::ColorF(0.95f, 0.81f, 0.56f, 1.0f);
            pal.starCore   = D2D1::ColorF(1.00f, 0.99f, 0.94f, 1.0f);
            pal.starAccent = D2D1::ColorF(1.00f, 0.96f, 0.87f, 1.0f);
            pal.lineGlow   = D2D1::ColorF(0.95f, 0.81f, 0.56f, 1.0f);
            pal.lineCore   = D2D1::ColorF(1.00f, 0.96f, 0.87f, 1.0f);
            pal.heroText   = D2D1::ColorF(0.99f, 0.99f, 1.00f, 1.0f);
            pal.mutedText  = D2D1::ColorF(0.75f, 0.76f, 0.79f, 1.0f);
        } else {
            pal.starBloom  = D2D1::ColorF(0.96f, 0.78f, 0.52f, 1.0f);
            pal.starCore   = D2D1::ColorF(0.92f, 0.96f, 1.00f, 1.0f);
            pal.starAccent = D2D1::ColorF(0.78f, 0.88f, 1.00f, 1.0f);
            pal.lineGlow   = D2D1::ColorF(0.96f, 0.84f, 0.66f, 1.0f);
            pal.lineCore   = D2D1::ColorF(0.92f, 0.94f, 0.96f, 1.0f);
            pal.heroText   = D2D1::ColorF(0.99f, 0.99f, 1.00f, 1.0f);
            pal.mutedText  = D2D1::ColorF(0.68f, 0.70f, 0.74f, 1.0f);
        }
        return pal;
    }
}

float LiveLyricsRenderer::rand01() {
    uint32_t x = m_rngState;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    m_rngState = x ? x : 0x9E3779B9u;
    return static_cast<float>(m_rngState & 0x00FFFFFFu) / 16777216.0f;
}

float LiveLyricsRenderer::randRange(float lo, float hi) {
    if (hi < lo) return lo;
    return lo + (hi - lo) * rand01();
}

void LiveLyricsRenderer::buildRealConstellationPlan(const LiveLyricsRenderParams& p, int lineIdx) {
    m_constPlan = RealConstellationPlan{};
    m_rngState ^= static_cast<uint32_t>(GetTickCount64() & 0xFFFFFFFFu) ^ (static_cast<uint32_t>(lineIdx + 1) * 2654435761u);

    // 70% real constellation template, 30% pure free-form star walk for extra variety
    if (rand01() > 0.70f) return;

    int tplIdx = static_cast<int>(rand01() * static_cast<float>(kConstellationCount)) % kConstellationCount;
    if (tplIdx == m_lastConstTemplate && kConstellationCount > 1) {
        tplIdx = (tplIdx + 1 + static_cast<int>(rand01() * static_cast<float>(kConstellationCount - 1))) % kConstellationCount;
    }
    m_lastConstTemplate = tplIdx;

    const ConstellationTemplate& tpl = kConstellations[tplIdx];
    const float sc = p.scale;
    const float cx = p.logW * 0.5f;
    const float cy = p.logH * 0.49f;

    const float marginX = 165.0f * sc;
    const float marginY = 145.0f * sc;
    float minX = std::max(marginX, cx - std::min(p.logW * 0.38f, 430.0f * sc));
    float maxX = std::min(p.logW - marginX, cx + std::min(p.logW * 0.38f, 430.0f * sc));
    float minY = std::max(marginY, cy - std::min(p.logH * 0.32f, 235.0f * sc));
    float maxY = std::min(p.logH - marginY, cy + std::min(p.logH * 0.32f, 235.0f * sc));
    if (maxX < minX) { minX = cx; maxX = cx; }
    if (maxY < minY) { minY = cy; maxY = cy; }

    // Random anchor anywhere inside safe bounds (not locked to center)
    float anchorX = randRange(minX, maxX);
    float anchorY = randRange(minY, maxY);

    float rot = randRange(0.0f, 2.0f * kPi);
    float cosR = std::cos(rot);
    float sinR = std::sin(rot);
    float flipX = (rand01() < 0.5f) ? -1.0f : 1.0f;
    float flipY = (rand01() < 0.5f) ? -1.0f : 1.0f;
    float rx = std::min(p.logW * 0.24f, 240.0f * sc) * randRange(0.82f, 1.18f);
    float ry = std::min(p.logH * 0.22f, 165.0f * sc) * randRange(0.82f, 1.18f);

    std::vector<int> order(tpl.starCount);
    for (int i = 0; i < tpl.starCount; ++i) order[i] = i;
    if (rand01() < 0.5f) {
        std::reverse(order.begin(), order.end());
    }

    // Map template star index -> index in plannedPts
    std::vector<int> tplToPlanned(tpl.starCount, -1);
    m_constPlan.plannedPts.reserve(tpl.starCount);
    m_constPlan.plannedParents.reserve(tpl.starCount);

    for (int step = 0; step < tpl.starCount; ++step) {
        int rawIdx = order[step];
        StarPointNorm sp = tpl.stars[rawIdx];

        float sx = sp.x * flipX * rx;
        float sy = sp.y * flipY * ry;
        float wx = sx * cosR - sy * sinR + randRange(-24.0f, 24.0f) * sc;
        float wy = sx * sinR + sy * cosR + randRange(-20.0f, 20.0f) * sc;

        // If rotated/flipped extent pushes outside safe bounds, shift anchor cleanly
        if (anchorX + wx < minX) anchorX = minX - wx;
        if (anchorX + wx > maxX) anchorX = maxX - wx;
        if (anchorY + wy < minY) anchorY = minY - wy;
        if (anchorY + wy > maxY) anchorY = maxY - wy;

        int parentPlanned = -1;
        if (step > 0) {
            // Prefer a real constellation edge to a previously placed star; fallback to previous planned star
            for (int e = 0; e < tpl.edgeCount; ++e) {
                int ea = tpl.edges[e].a;
                int eb = tpl.edges[e].b;
                if (ea == rawIdx && tplToPlanned[eb] >= 0) {
                    parentPlanned = tplToPlanned[eb];
                    break;
                }
                if (eb == rawIdx && tplToPlanned[ea] >= 0) {
                    parentPlanned = tplToPlanned[ea];
                    break;
                }
            }
            if (parentPlanned < 0) {
                parentPlanned = step - 1;
            }
        }

        tplToPlanned[rawIdx] = step;
        m_constPlan.plannedPts.push_back({ anchorX + wx, anchorY + wy });
        m_constPlan.plannedParents.push_back(parentPlanned);
    }

    m_constPlan.templateIdx = tplIdx;
    m_constPlan.active = !m_constPlan.plannedPts.empty();
    m_constPlan.nextSlot = 0;
}

bool LiveLyricsRenderer::initialize(ID2D1Factory* factory, ID2D1DeviceContext* ctx, IDWriteFactory* dwrite) {
    m_factory = factory;
    m_ctx = ctx;
    m_dwrite = dwrite;
    if (!m_factory || !m_ctx || !m_dwrite) return false;

    m_rngState = static_cast<uint32_t>(GetTickCount64() ^ 0xA341316Cu);
    m_ctx->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f), &m_brush);

    D2D1_STROKE_STYLE_PROPERTIES sp = D2D1::StrokeStyleProperties(
        D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND,
        D2D1_LINE_JOIN_ROUND);
    m_factory->CreateStrokeStyle(sp, nullptr, 0, &m_roundStroke);

    m_dwrite->CreateTextFormat(L"Segoe UI Variable Display", nullptr,
        DWRITE_FONT_WEIGHT_LIGHT, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
        24.0f, L"en-US", &m_optimaFmt);
    centerFormat(m_optimaFmt.Get());

    m_dwrite->CreateTextFormat(L"Georgia", nullptr,
        DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_ITALIC, DWRITE_FONT_STRETCH_NORMAL,
        52.0f, L"en-US", &m_didotItalicFmt);
    centerFormat(m_didotItalicFmt.Get());

    m_dwrite->CreateTextFormat(L"Georgia", nullptr,
        DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_ITALIC, DWRITE_FONT_STRETCH_NORMAL,
        36.0f, L"en-US", &m_driftItalicFmt);
    leadingFormat(m_driftItalicFmt.Get());

    m_dwrite->CreateTextFormat(L"Georgia", nullptr,
        DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
        36.0f, L"en-US", &m_driftRegularFmt);
    leadingFormat(m_driftRegularFmt.Get());

    m_dwrite->CreateTextFormat(L"Georgia", nullptr,
        DWRITE_FONT_WEIGHT_BOLD, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
        36.0f, L"en-US", &m_driftBoldFmt);
    leadingFormat(m_driftBoldFmt.Get());

    m_dwrite->CreateTextFormat(L"Segoe UI Variable Display", nullptr,
        DWRITE_FONT_WEIGHT_EXTRA_BOLD, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_CONDENSED,
        58.0f, L"en-US", &m_editorialFmt);
    centerFormat(m_editorialFmt.Get());

    m_dwrite->CreateTextFormat(L"Segoe UI Variable Display", nullptr,
        DWRITE_FONT_WEIGHT_BOLD, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
        62.0f, L"en-US", &m_matrixSubFmt);
    centerFormat(m_matrixSubFmt.Get());

    m_dwrite->CreateTextFormat(L"Segoe UI Variable Display", nullptr,
        DWRITE_FONT_WEIGHT_BLACK, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
        88.0f, L"en-US", &m_matrixHeroFmt);
    centerFormat(m_matrixHeroFmt.Get());

    m_dwrite->CreateTextFormat(L"Segoe UI Variable Text", nullptr,
        DWRITE_FONT_WEIGHT_MEDIUM, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
        15.0f, L"en-US", &m_constSmallFmt);
    centerFormat(m_constSmallFmt.Get());

    m_dwrite->CreateTextFormat(L"Segoe UI Variable Display", nullptr,
        DWRITE_FONT_WEIGHT_EXTRA_BOLD, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
        28.0f, L"en-US", &m_constBoldFmt);
    centerFormat(m_constBoldFmt.Get());

    m_dwrite->CreateTextFormat(L"Segoe UI Variable Display", nullptr,
        DWRITE_FONT_WEIGHT_BLACK, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
        46.0f, L"en-US", &m_constActiveFmt);
    centerFormat(m_constActiveFmt.Get());

    m_dwrite->CreateTextFormat(L"Segoe UI Variable Display", nullptr,
        DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
        24.0f, L"en-US", &m_statusTitleFmt);
    centerFormat(m_statusTitleFmt.Get());

    m_dwrite->CreateTextFormat(L"Segoe UI Variable Text", nullptr,
        DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
        14.0f, L"en-US", &m_statusSubFmt);
    centerFormat(m_statusSubFmt.Get());

    return true;
}

void LiveLyricsRenderer::drawSmoothSpline(const std::vector<D2D1_POINT_2F>& pts,
                                          D2D1_COLOR_F glowCol, D2D1_COLOR_F coreCol,
                                          float glowW, float coreW, float alpha) {
    if (pts.size() < 2 || alpha < 0.005f) return;

    ComPtr<ID2D1PathGeometry> path;
    ComPtr<ID2D1GeometrySink> sink;
    if (FAILED(m_factory->CreatePathGeometry(&path)) || FAILED(path->Open(&sink))) return;

    const size_t n = pts.size();
    std::vector<D2D1_POINT_2F> tangents(n);
    for (size_t i = 0; i < n; ++i) {
        D2D1_POINT_2F pPrev = (i > 0) ? pts[i - 1] : pts[0];
        D2D1_POINT_2F pNext = (i + 1 < n) ? pts[i + 1] : pts[n - 1];
        tangents[i] = { (pNext.x - pPrev.x) * 0.48f, (pNext.y - pPrev.y) * 0.48f };
    }

    sink->BeginFigure(pts[0], D2D1_FIGURE_BEGIN_HOLLOW);
    for (size_t i = 0; i + 1 < n; ++i) {
        D2D1_POINT_2F c1 = { pts[i].x + tangents[i].x / 3.0f,         pts[i].y + tangents[i].y / 3.0f };
        D2D1_POINT_2F c2 = { pts[i + 1].x - tangents[i + 1].x / 3.0f, pts[i + 1].y - tangents[i + 1].y / 3.0f };
        sink->AddBezier(D2D1::BezierSegment(c1, c2, pts[i + 1]));
    }
    sink->EndFigure(D2D1_FIGURE_END_OPEN);
    sink->Close();

    m_brush->SetColor(glowCol);
    m_brush->SetOpacity(0.20f * alpha);
    m_ctx->DrawGeometry(path.Get(), m_brush.Get(), glowW, m_roundStroke.Get());

    m_brush->SetColor(coreCol);
    m_brush->SetOpacity(0.76f * alpha);
    m_ctx->DrawGeometry(path.Get(), m_brush.Get(), coreW, m_roundStroke.Get());
}

void LiveLyricsRenderer::drawFourPointStar(float cx, float cy, float outerR, float innerR,
                                           D2D1_COLOR_F col, float alpha) {
    ComPtr<ID2D1PathGeometry> geo;
    ComPtr<ID2D1GeometrySink> sink;
    if (FAILED(m_factory->CreatePathGeometry(&geo)) || FAILED(geo->Open(&sink))) return;

    D2D1_POINT_2F pts[8];
    for (int i = 0; i < 8; ++i) {
        float ang = static_cast<float>(i) * (kPi * 0.25f) - kPi * 0.5f;
        float r = (i % 2 == 0) ? outerR : innerR;
        pts[i] = { cx + std::cos(ang) * r, cy + std::sin(ang) * r };
    }
    sink->BeginFigure(pts[0], D2D1_FIGURE_BEGIN_FILLED);
    for (int i = 1; i < 8; ++i) sink->AddLine(pts[i]);
    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    sink->Close();

    m_brush->SetColor(col);
    m_brush->SetOpacity(alpha);
    m_ctx->FillGeometry(geo.Get(), m_brush.Get());
}

void LiveLyricsRenderer::drawEightPointStar(float cx, float cy, float outerR,
                                            D2D1_COLOR_F bloomCol, D2D1_COLOR_F accentCol, float alpha) {
    D2D1_GRADIENT_STOP stops[3] = {
        { 0.00f, D2D1::ColorF(bloomCol.r, bloomCol.g, bloomCol.b, 0.52f * alpha) },
        { 0.45f, D2D1::ColorF(bloomCol.r, bloomCol.g, bloomCol.b, 0.20f * alpha) },
        { 1.00f, D2D1::ColorF(bloomCol.r, bloomCol.g, bloomCol.b, 0.0f) }
    };
    ComPtr<ID2D1GradientStopCollection> sc;
    ComPtr<ID2D1RadialGradientBrush> br;
    if (SUCCEEDED(m_ctx->CreateGradientStopCollection(stops, 3, &sc)) &&
        SUCCEEDED(m_ctx->CreateRadialGradientBrush(
            D2D1::RadialGradientBrushProperties({ cx, cy }, { 0.0f, 0.0f }, outerR * 2.7f, outerR * 2.7f),
            sc.Get(), &br))) {
        m_ctx->FillEllipse(D2D1::Ellipse({ cx, cy }, outerR * 2.7f, outerR * 2.7f), br.Get());
    }

    m_brush->SetColor(accentCol);
    m_brush->SetOpacity(0.55f * alpha);
    m_ctx->DrawLine({ cx - outerR * 1.65f, cy }, { cx + outerR * 1.65f, cy }, m_brush.Get(), 0.9f);
    m_ctx->DrawLine({ cx, cy - outerR * 1.65f }, { cx, cy + outerR * 1.65f }, m_brush.Get(), 0.9f);

    drawFourPointStar(cx, cy, outerR, outerR * 0.24f, lerpColor(accentCol, D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f), 0.55f), alpha);

    D2D1_MATRIX_3X2_F prev;
    m_ctx->GetTransform(&prev);
    m_ctx->SetTransform(D2D1::Matrix3x2F::Rotation(45.0f, { cx, cy }) * prev);
    drawFourPointStar(cx, cy, outerR * 0.58f, outerR * 0.14f, accentCol, alpha * 0.85f);
    m_ctx->SetTransform(prev);
}

// ============================================================================
// Style 0: Node — Open orbital horseshoe Bezier structure
// ============================================================================
void LiveLyricsRenderer::spawnNodeLine(const LiveLyricsRenderParams& p, const LyricLine& line, int lineIdx) {
    m_nodeExiting = std::move(m_nodeCur);
    m_nodeCur = NodeGroup{};
    if (line.words.empty()) return;

    m_rngState ^= static_cast<uint32_t>(GetTickCount64() & 0xFFFFFFFFu) ^ (static_cast<uint32_t>(lineIdx + 1) * 2654435761u);

    const float cx = p.logW * 0.5f;
    const float cy = p.logH * 0.52f;
    const float sc = clampSafe(p.scale, 0.70f, 1.40f);
    const size_t n = line.words.size();

    const float rx = std::min(p.logW * 0.31f, 330.0f * sc);
    const float ry = std::min(p.logH * 0.22f, 155.0f * sc);
    const bool mirrorX = (lineIdx % 2 == 1);

    const float startDeg = 28.0f + randRange(-8.0f, 10.0f);
    const float endDeg   = 270.0f + randRange(-6.0f, 6.0f);

    m_nodeCur.words.reserve(n);
    for (size_t i = 0; i < n; ++i) {
        NodeWord nw;
        nw.text = line.words[i].text;
        nw.isHero = (i + 1 == n);
        nw.sizeScale = 1.0f;
        nw.alpha = 0.0f;

        float frac = (n > 1) ? (static_cast<float>(i) / static_cast<float>(n - 1)) : 1.0f;
        float deg = startDeg + frac * (endDeg - startDeg);
        float rad = deg * (kPi / 180.0f);

        float rJitter = (i + 1 == n) ? 1.0f : randRange(0.92f, 1.08f);
        float ox = std::cos(rad) * rx * rJitter * (mirrorX ? -1.0f : 1.0f);
        float oy = std::sin(rad) * ry * rJitter;

        nw.x = cx + ox;
        nw.y = cy + oy;

        float dirX = std::cos(rad) * (mirrorX ? -1.0f : 1.0f);
        float dirY = std::sin(rad);
        if (oy < -ry * 0.55f) {
            nw.labelOffX = 0.0f;
            nw.labelOffY = -56.0f * sc;
        } else if (std::fabs(dirX) > 0.78f && std::fabs(dirY) < 0.45f) {
            nw.labelOffX = (dirX < 0.0f ? -1.0f : 1.0f) * (36.0f + static_cast<float>(nw.text.size()) * 5.0f) * sc;
            nw.labelOffY = 0.0f;
        } else {
            nw.labelOffX = dirX * 26.0f * sc;
            nw.labelOffY = 34.0f * sc;
        }

        m_nodeCur.words.push_back(std::move(nw));
    }

    float tailRad = (endDeg + 52.0f) * (kPi / 180.0f);
    m_nodeCur.tailPt = {
        cx + std::cos(tailRad) * rx * 0.96f * (mirrorX ? -1.0f : 1.0f),
        cy + std::sin(tailRad) * ry * 0.88f
    };
    m_nodeCur.hasTail = (n >= 2);
}

void LiveLyricsRenderer::drawNodeStyle(const LiveLyricsRenderParams& p, const LyricsPalette& pal,
                                       float dt, int activeWordIdx, float visAlpha) {
    const float sc = p.scale;
    const float cx = p.logW * 0.5f;
    const float cy = p.logH * 0.50f;

    {
        float rad = std::min(p.logW, p.logH) * 0.44f;
        D2D1_GRADIENT_STOP stops[2] = {
            { 0.0f, D2D1::ColorF(pal.starBloom.r, pal.starBloom.g, pal.starBloom.b, 0.085f * visAlpha) },
            { 1.0f, D2D1::ColorF(pal.starBloom.r, pal.starBloom.g, pal.starBloom.b, 0.0f) }
        };
        ComPtr<ID2D1GradientStopCollection> scCol;
        ComPtr<ID2D1RadialGradientBrush> br;
        if (SUCCEEDED(m_ctx->CreateGradientStopCollection(stops, 2, &scCol)) &&
            SUCCEEDED(m_ctx->CreateRadialGradientBrush(
                D2D1::RadialGradientBrushProperties({ cx, cy }, { 0.0f, 0.0f }, rad, rad),
                scCol.Get(), &br))) {
            m_ctx->FillEllipse(D2D1::Ellipse({ cx, cy }, rad, rad), br.Get());
        }
    }

    for (auto it = m_nodeExiting.words.begin(); it != m_nodeExiting.words.end(); ) {
        it->alpha = expSmooth(it->alpha, 0.0f, 6.5f, dt);
        if (it->alpha < 0.01f) it = m_nodeExiting.words.erase(it);
        else ++it;
    }

    for (size_t i = 0; i < m_nodeCur.words.size(); ++i) {
        auto& nw = m_nodeCur.words[i];
        nw.alpha = expSmooth(nw.alpha, 1.0f, 7.0f, dt);
        bool spoken = (static_cast<int>(i) == activeWordIdx);
        nw.activeBlend = expSmooth(nw.activeBlend, spoken ? 1.0f : 0.0f, 9.0f, dt);
    }

    if (!m_nodeCur.words.empty()) {
        int idx = clampSafe(activeWordIdx, 0, static_cast<int>(m_nodeCur.words.size()) - 1);
        if (!m_nodeStarInit) {
            m_nodeStarX = m_nodeCur.words[idx].x;
            m_nodeStarY = m_nodeCur.words[idx].y;
            m_nodeStarInit = true;
        } else {
            m_nodeStarX = expSmooth(m_nodeStarX, m_nodeCur.words[idx].x, 9.5f, dt);
            m_nodeStarY = expSmooth(m_nodeStarY, m_nodeCur.words[idx].y, 9.5f, dt);
        }
    }

    auto renderGroup = [&](const NodeGroup& grp, bool isLive) {
        if (grp.words.empty()) return;

        float baseAlpha = grp.words[0].alpha * visAlpha;
        if (baseAlpha < 0.01f) return;

        std::vector<D2D1_POINT_2F> pts;
        pts.reserve(grp.words.size() + 1);
        for (const auto& nw : grp.words) pts.push_back({ nw.x, nw.y });
        if (grp.hasTail) pts.push_back(grp.tailPt);

        drawSmoothSpline(pts, pal.lineGlow, pal.lineCore, 3.4f * sc, 1.05f * sc, baseAlpha * 0.72f);

        if (isLive && grp.words.size() >= 2 && activeWordIdx > 0) {
            int hi = clampSafe(activeWordIdx, 1, static_cast<int>(grp.words.size()) - 1);
            std::vector<D2D1_POINT_2F> hiPts = {
                { grp.words[hi - 1].x, grp.words[hi - 1].y },
                { grp.words[hi].x,     grp.words[hi].y }
            };
            D2D1_POINT_2F mid = {
                (hiPts[0].x + hiPts[1].x) * 0.5f,
                (hiPts[0].y + hiPts[1].y) * 0.5f
            };
            float mdx = mid.x - cx;
            float mdy = mid.y - cy;
            float mlen = std::max(1.0f, std::hypot(mdx, mdy));
            D2D1_POINT_2F archMid = { mid.x + (mdx / mlen) * 26.0f * sc, mid.y + (mdy / mlen) * 22.0f * sc };
            std::vector<D2D1_POINT_2F> glowSeg = { hiPts[0], archMid, hiPts[1] };
            drawSmoothSpline(glowSeg, pal.starBloom, pal.starCore, 6.2f * sc, 2.2f * sc, baseAlpha);
        }

        if (grp.hasTail) {
            drawFourPointStar(grp.tailPt.x, grp.tailPt.y, 4.5f * sc, 2.2f * sc,
                              pal.starCore, 0.85f * baseAlpha);
        }

        for (size_t i = 0; i < grp.words.size(); ++i) {
            const auto& nw = grp.words[i];
            float a = nw.alpha * visAlpha;
            if (a < 0.01f) continue;

            D2D1_COLOR_F vCol = (i % 2 == 0) ? pal.starBloom : pal.starAccent;
            drawFourPointStar(nw.x, nw.y, 6.5f * sc, 1.8f * sc, vCol, 0.88f * a);

            bool showClimaxType = isLive ? (nw.activeBlend > 0.35f) : nw.isHero;
            IDWriteTextFormat* fmt = showClimaxType ? m_didotItalicFmt.Get() : m_optimaFmt.Get();
            if (!fmt) continue;

            float ws = sc * (showClimaxType ? (0.94f + 0.10f * nw.activeBlend) : 1.0f);
            float lblX = nw.x + nw.labelOffX;
            float lblY = nw.y + (showClimaxType && nw.labelOffY > -42.0f * sc ? -52.0f * sc : nw.labelOffY);

            D2D1_MATRIX_3X2_F prev;
            m_ctx->GetTransform(&prev);
            m_ctx->SetTransform(
                D2D1::Matrix3x2F::Scale(ws, ws) *
                D2D1::Matrix3x2F::Translation(lblX, lblY) * prev);

            D2D1_COLOR_F txtCol = lerpColor(pal.mutedText, pal.heroText, showClimaxType ? 1.0f : nw.activeBlend);
            m_brush->SetColor(txtCol);
            m_brush->SetOpacity(a * (showClimaxType ? 1.0f : 0.82f));
            m_ctx->DrawTextW(nw.text.c_str(), static_cast<UINT32>(nw.text.size()), fmt,
                             D2D1::RectF(-260.0f, -38.0f, 260.0f, 38.0f), m_brush.Get());
            m_ctx->SetTransform(prev);
        }
    };

    renderGroup(m_nodeExiting, false);
    renderGroup(m_nodeCur, true);

    if (!m_nodeCur.words.empty()) {
        drawEightPointStar(m_nodeStarX, m_nodeStarY, 22.0f * sc,
                           pal.starBloom, pal.starAccent,
                           m_nodeCur.words[0].alpha * visAlpha);
    }
}

// ============================================================================
// Style 1: Drift — 3D Starline journey with sculpted stars & split editorial serif
// ============================================================================
void LiveLyricsRenderer::drawDriftStyle(const LiveLyricsRenderParams& p, const LyricsPalette& pal,
                                        const LyricsSnapshot& lyrics, int lineIdx, float lineProg,
                                        float dt, float visAlpha) {
    if (!m_driftItalicFmt || !m_driftRegularFmt || !m_driftBoldFmt) return;

    const float sc = p.scale;
    const float cx = p.logW * 0.5f;
    const float cy = p.logH * 0.47f;
    const float focal = 680.0f;
    const float t = p.animTime;

    float targetS = static_cast<float>(lineIdx) + lineProg * 0.24f;
    if (!m_driftInit || std::fabs(targetS - m_driftCamS) > 3.5f) {
        m_driftCamS = targetS;
        m_driftCamVel = 0.0f;
        m_driftInit = true;
    } else {
        const float k = 28.0f;
        const float c = 10.6f;
        m_driftCamVel += (k * (targetS - m_driftCamS) - c * m_driftCamVel) * dt;
        m_driftCamS += m_driftCamVel * dt;
    }

    Vec3 cam = evalDriftWorld(m_driftCamS);

    auto project3D = [&](const Vec3& w, float& sx, float& sy, float& persp) -> bool {
        float dz = (w.z - cam.z) + focal;
        if (dz < 70.0f) return false;
        persp = focal / dz;
        sx = cx + (w.x - cam.x) * persp * sc;
        sy = cy + (w.y - cam.y) * persp * sc;
        return true;
    };

    const float zWrap = 2200.0f;
    for (int i = 0; i < 36; ++i) {
        float wx = (hashInt01(i * 41 + 3) - 0.5f) * 2100.0f + cam.x;
        float wy = (hashInt01(i * 67 + 11) - 0.5f) * 1200.0f + cam.y;
        float wzBase = hashInt01(i * 97 + 19) * zWrap;
        float relZ = std::fmod(wzBase - cam.z * 0.85f, zWrap);
        if (relZ < 0.0f) relZ += zWrap;
        float dz = relZ + 90.0f;
        float persp = focal / dz;
        float sx = cx + (wx - cam.x) * persp * sc;
        float sy = cy + (wy - cam.y) * persp * sc;
        if (sx < -20.0f || sx > p.logW + 20.0f || sy < -20.0f || sy > p.logH + 20.0f) continue;

        float depthA = smoothstep01(1.0f - relZ / zWrap) * smoothstep01(relZ / 220.0f);
        float tw = 0.55f + 0.45f * std::sin(t * 1.5f + static_cast<float>(i) * 1.3f);
        float rad = clampSafe(1.35f * persp * sc, 0.7f, 2.2f);
        m_brush->SetColor(pal.lineCore);
        m_brush->SetOpacity(depthA * tw * 0.62f * visAlpha);
        m_ctx->FillEllipse(D2D1::Ellipse({ sx, sy }, rad, rad), m_brush.Get());
    }

    drawFourPointStar(p.logW - 58.0f * sc, 12.0f * sc,
                      22.0f * sc, 5.0f * sc, pal.starCore, 0.70f * visAlpha);

    std::vector<D2D1_POINT_2F> pathPts;
    pathPts.reserve(56);
    const float sStart = m_driftCamS - 0.58f;
    const float sEnd   = m_driftCamS + 3.60f;
    const int steps = 52;
    for (int i = 0; i <= steps; ++i) {
        float s = sStart + (sEnd - sStart) * (static_cast<float>(i) / static_cast<float>(steps));
        Vec3 wp = evalDriftWorld(s);
        float sx = 0.0f, sy = 0.0f, persp = 1.0f;
        if (project3D(wp, sx, sy, persp)) {
            pathPts.push_back({ sx, sy });
        }
    }
    drawSmoothSpline(pathPts, pal.lineGlow, pal.lineCore, 5.0f * sc, 1.55f * sc, visAlpha * 0.92f);

    const int minIdx = std::max(0, static_cast<int>(std::floor(m_driftCamS)) - 1);
    const int maxIdx = std::min(static_cast<int>(lyrics.lines.size()) - 1,
                                static_cast<int>(std::ceil(m_driftCamS)) + 3);

    for (int idx = maxIdx; idx >= minIdx; --idx) {
        Vec3 wp = evalDriftWorld(static_cast<float>(idx));
        float sx = 0.0f, sy = 0.0f, persp = 1.0f;
        if (!project3D(wp, sx, sy, persp)) continue;

        float relS = static_cast<float>(idx) - m_driftCamS;
        float starAlpha = (relS < 0.0f)
            ? smoothstep01(1.0f + relS * 1.75f)
            : smoothstep01(1.0f - relS * 0.23f);
        starAlpha *= visAlpha;
        if (starAlpha < 0.01f) continue;

        float heroBlend = smoothstep01(1.0f - std::fabs(relS) / 0.72f);
        float sScale = persp * sc;

        if (heroBlend > 0.02f) {
            float bloomR = (32.0f + 16.0f * heroBlend) * sScale;
            D2D1_GRADIENT_STOP stops[3] = {
                { 0.00f, D2D1::ColorF(pal.starCore.r, pal.starCore.g, pal.starCore.b, 0.48f * heroBlend * starAlpha) },
                { 0.42f, D2D1::ColorF(pal.starBloom.r, pal.starBloom.g, pal.starBloom.b, 0.20f * heroBlend * starAlpha) },
                { 1.00f, D2D1::ColorF(pal.starBloom.r, pal.starBloom.g, pal.starBloom.b, 0.0f) }
            };
            ComPtr<ID2D1GradientStopCollection> scCol;
            ComPtr<ID2D1RadialGradientBrush> br;
            if (SUCCEEDED(m_ctx->CreateGradientStopCollection(stops, 3, &scCol)) &&
                SUCCEEDED(m_ctx->CreateRadialGradientBrush(
                    D2D1::RadialGradientBrushProperties({ sx, sy }, { 0.0f, 0.0f }, bloomR, bloomR),
                    scCol.Get(), &br))) {
                m_ctx->FillEllipse(D2D1::Ellipse({ sx, sy }, bloomR, bloomR), br.Get());
            }

            m_brush->SetColor(pal.lineCore);
            m_brush->SetOpacity(0.76f * heroBlend * starAlpha);
            m_ctx->DrawLine({ sx - 50.0f * sScale, sy }, { sx + 50.0f * sScale, sy }, m_brush.Get(), 0.95f * sScale);
            m_ctx->DrawLine({ sx, sy - 44.0f * sScale }, { sx, sy + 44.0f * sScale }, m_brush.Get(), 0.95f * sScale);
        }

        float outerR = (12.5f + 10.5f * heroBlend) * sScale;
        float innerR = (2.2f + 1.5f * heroBlend) * sScale;
        D2D1_COLOR_F starCol = (heroBlend > 0.4f) ? pal.starCore : pal.starAccent;
        drawFourPointStar(sx, sy, outerR, innerR, starCol, starAlpha);

        float textAlpha = (relS < 0.0f)
            ? smoothstep01(1.0f + relS * 2.1f)
            : smoothstep01(1.0f - relS * 0.92f);
        textAlpha *= visAlpha;
        if (textAlpha < 0.015f) continue;

        DriftSplitLine dl = buildDriftSplit(lyrics.lines[idx]);
        if (!dl.valid) continue;

        const float spW = 11.0f;
        float wLeftIt  = measureTextWidth(m_dwrite, m_driftItalicFmt.Get(), dl.leftItalic);
        float wLeftReg = measureTextWidth(m_dwrite, m_driftRegularFmt.Get(), dl.leftRegular);
        float leftTotal = wLeftIt + (!dl.leftItalic.empty() && !dl.leftRegular.empty() ? spW : 0.0f) + wLeftReg;

        float wRightReg = measureTextWidth(m_dwrite, m_driftRegularFmt.Get(), dl.rightRegular);
        float wRightBld = measureTextWidth(m_dwrite, m_driftBoldFmt.Get(), dl.rightBold);
        float rightTotal = wRightReg + (!dl.rightRegular.empty() && !dl.rightBold.empty() ? spW : 0.0f) + wRightBld;

        float maxSide = std::max(leftTotal, rightTotal);
        float availSide = std::max(180.0f, (p.logW * 0.43f) / sc - 54.0f);
        float fit = (maxSide > availSide) ? (availSide / maxSide) : 1.0f;
        float textSc = sScale * fit;
        const float starGap = 50.0f;

        D2D1_MATRIX_3X2_F prev;
        m_ctx->GetTransform(&prev);
        m_ctx->SetTransform(
            D2D1::Matrix3x2F::Scale(textSc, textSc) *
            D2D1::Matrix3x2F::Translation(sx, sy) * prev);

        float lx = -starGap - leftTotal;
        if (!dl.leftItalic.empty()) {
            m_brush->SetColor(pal.mutedText);
            m_brush->SetOpacity(0.90f * textAlpha);
            m_ctx->DrawTextW(dl.leftItalic.c_str(), static_cast<UINT32>(dl.leftItalic.size()),
                             m_driftItalicFmt.Get(), D2D1::RectF(lx, -34.0f, lx + wLeftIt + 24.0f, 34.0f),
                             m_brush.Get());
            lx += wLeftIt + spW;
        }
        if (!dl.leftRegular.empty()) {
            m_brush->SetColor(pal.mutedText);
            m_brush->SetOpacity(0.86f * textAlpha);
            m_ctx->DrawTextW(dl.leftRegular.c_str(), static_cast<UINT32>(dl.leftRegular.size()),
                             m_driftRegularFmt.Get(), D2D1::RectF(lx, -34.0f, lx + wLeftReg + 24.0f, 34.0f),
                             m_brush.Get());
        }

        float rx = starGap;
        if (!dl.rightRegular.empty()) {
            m_brush->SetColor(pal.mutedText);
            m_brush->SetOpacity(0.88f * textAlpha);
            m_ctx->DrawTextW(dl.rightRegular.c_str(), static_cast<UINT32>(dl.rightRegular.size()),
                             m_driftRegularFmt.Get(), D2D1::RectF(rx, -34.0f, rx + wRightReg + 24.0f, 34.0f),
                             m_brush.Get());
            rx += wRightReg + spW;
        }
        if (!dl.rightBold.empty()) {
            m_brush->SetColor(pal.heroText);
            m_brush->SetOpacity(textAlpha);
            m_ctx->DrawTextW(dl.rightBold.c_str(), static_cast<UINT32>(dl.rightBold.size()),
                             m_driftBoldFmt.Get(), D2D1::RectF(rx, -34.0f, rx + wRightBld + 32.0f, 34.0f),
                             m_brush.Get());
        }

        m_ctx->SetTransform(prev);
    }
}

// ============================================================================
// Style 2: Editorial — Vocal-locked AMV kinetic poster words + emojis
// ============================================================================
void LiveLyricsRenderer::spawnEditorialLine(const LiveLyricsRenderParams& p, const LyricLine& line, int lineIdx) {
    for (auto& w : m_edWords) m_edExiting.push_back(std::move(w));
    m_edWords.clear();
    if (m_edExiting.size() > 20) m_edExiting.erase(m_edExiting.begin(), m_edExiting.end() - 20);
    if (line.words.empty()) return;

    m_rngState ^= static_cast<uint32_t>(GetTickCount64() & 0xFFFFFFFFu) ^ (static_cast<uint32_t>(lineIdx + 1) * 2654435761u);

    const float cx = p.logW * 0.5f;
    const float cy = p.logH * 0.48f;
    const float sc = clampSafe(p.scale, 0.70f, 1.40f);
    const size_t n = line.words.size();

    size_t heroIdx = 0;
    size_t bestLen = 0;
    for (size_t i = 0; i < n; ++i) {
        if (!isMinorWord(line.words[i].text) && line.words[i].text.size() >= bestLen) {
            bestLen = line.words[i].text.size();
            heroIdx = i;
        }
    }

    m_edCamScale = 1.08f;
    m_edCamX = randRange(-26.0f, 26.0f) * sc;
    m_edCamY = randRange(-18.0f, 18.0f) * sc;

    for (size_t i = 0; i < n; ++i) {
        EditorialWord ew;
        ew.text = line.words[i].text;
        if (const wchar_t* em = matchContextEmoji(ew.text)) ew.emoji = em;
        ew.colorVariant = static_cast<int>(i % 3);
        ew.sizeScale = (i == heroIdx) ? randRange(1.25f, 1.50f)
                     : (isMinorWord(ew.text) ? randRange(0.72f, 0.88f) : randRange(0.95f, 1.20f));

        int row = (n <= 3) ? 0 : ((i < (n + 1) / 2) ? 0 : 1);
        size_t rowCount = (n <= 3) ? n : ((row == 0) ? ((n + 1) / 2) : (n - (n + 1) / 2));
        size_t colIdx = (row == 0) ? i : (i - (n + 1) / 2);
        float colFrac = (rowCount > 1) ? (static_cast<float>(colIdx) / static_cast<float>(rowCount - 1)) : 0.5f;
        float rowSpan = std::min(p.logW * 0.66f, (170.0f + static_cast<float>(rowCount) * 142.0f) * sc);
        float rowY = (n <= 3) ? cy : ((row == 0) ? (cy - 68.0f * sc) : (cy + 68.0f * sc));

        ew.targetX = cx + (colFrac - 0.5f) * rowSpan;
        ew.targetY = rowY;

        float entryAng = randRange(0.0f, 2.0f * kPi);
        float entryDist = randRange(55.0f, 115.0f) * sc;
        ew.x = ew.targetX + std::cos(entryAng) * entryDist;
        ew.y = ew.targetY + std::sin(entryAng) * entryDist;

        float exitAng = randRange(0.0f, 2.0f * kPi);
        float exitSpd = randRange(80.0f, 150.0f) * sc;
        ew.exitVx = std::cos(exitAng) * exitSpd;
        ew.exitVy = std::sin(exitAng) * exitSpd;

        ew.angleDeg = randRange(-4.0f, 4.0f);
        ew.revealed = false;
        m_edWords.push_back(std::move(ew));
    }
}

void LiveLyricsRenderer::drawEditorialStyle(const LiveLyricsRenderParams& p, float dt,
                                            int activeWordIdx, float visAlpha) {
    if (!m_editorialFmt) return;
    const float sc = p.scale;

    m_edCamScale = expSmooth(m_edCamScale, 1.0f, 7.0f, dt);
    m_edCamX = expSmooth(m_edCamX, 0.0f, 6.5f, dt);
    m_edCamY = expSmooth(m_edCamY, 0.0f, 6.5f, dt);

    m_brush->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f));
    m_brush->SetOpacity(0.042f * visAlpha);
    const float step = 48.0f * sc;
    for (float gx = 0.0f; gx < p.logW; gx += step) m_ctx->DrawLine({ gx, 0.0f }, { gx, p.logH }, m_brush.Get(), 1.0f);
    for (float gy = 0.0f; gy < p.logH; gy += step) m_ctx->DrawLine({ 0.0f, gy }, { p.logW, gy }, m_brush.Get(), 1.0f);

    for (size_t i = 0; i < m_edWords.size(); ++i) {
        auto& w = m_edWords[i];
        if (static_cast<int>(i) <= activeWordIdx) w.revealed = true;
        if (!w.revealed) continue;

        w.vx += (115.0f * (w.targetX - w.x) - 21.0f * w.vx) * dt;
        w.vy += (115.0f * (w.targetY - w.y) - 21.0f * w.vy) * dt;
        w.x += w.vx * dt;
        w.y += w.vy * dt;
        w.alpha = expSmooth(w.alpha, 1.0f, 14.0f, dt);
        bool spoken = (static_cast<int>(i) == activeWordIdx);
        w.activeBlend = expSmooth(w.activeBlend, spoken ? 1.0f : 0.0f, 11.0f, dt);
    }

    for (auto it = m_edExiting.begin(); it != m_edExiting.end(); ) {
        it->x += it->exitVx * dt;
        it->y += it->exitVy * dt;
        it->alpha = expSmooth(it->alpha, 0.0f, 9.5f, dt);
        if (it->alpha < 0.01f) it = m_edExiting.erase(it);
        else ++it;
    }

    D2D1_MATRIX_3X2_F camPrev;
    m_ctx->GetTransform(&camPrev);
    m_ctx->SetTransform(
        D2D1::Matrix3x2F::Scale(m_edCamScale, m_edCamScale, { p.logW * 0.5f, p.logH * 0.5f }) *
        D2D1::Matrix3x2F::Translation(m_edCamX, m_edCamY) * camPrev);

    auto drawSet = [&](const std::vector<EditorialWord>& list) {
        for (const auto& w : list) {
            float a = w.alpha * visAlpha;
            if (a < 0.01f) continue;

            float ws = sc * w.sizeScale * (1.0f + 0.10f * w.activeBlend);
            D2D1_MATRIX_3X2_F prev;
            m_ctx->GetTransform(&prev);
            m_ctx->SetTransform(
                D2D1::Matrix3x2F::Scale(ws, ws) *
                D2D1::Matrix3x2F::Rotation(w.angleDeg) *
                D2D1::Matrix3x2F::Translation(w.x, w.y) * prev);

            D2D1_COLOR_F col = (w.colorVariant == 0)
                ? D2D1::ColorF(0.92f, 0.74f, 0.66f, 1.0f)
                : ((w.colorVariant == 1)
                    ? D2D1::ColorF(0.98f, 0.97f, 0.99f, 1.0f)
                    : D2D1::ColorF(0.95f, 0.66f, 0.74f, 1.0f));

            std::wstring label = w.emoji.empty() ? w.text : (w.text + L" " + w.emoji);
            m_brush->SetColor(col);
            m_brush->SetOpacity(a);
            m_ctx->DrawTextW(label.c_str(), static_cast<UINT32>(label.size()),
                m_editorialFmt.Get(), D2D1::RectF(-320.0f, -48.0f, 320.0f, 48.0f),
                m_brush.Get(), D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
            m_ctx->SetTransform(prev);
        }
    };

    drawSet(m_edExiting);
    drawSet(m_edWords);
    m_ctx->SetTransform(camPrev);
}

// ============================================================================
// Style 3: Matrix — Fixed stanza over fisheye grid + random directional whip-swipe
// ============================================================================
void LiveLyricsRenderer::spawnMatrixLine(const LyricLine& line, int lineIdx) {
    m_matrixPrev = m_matrixCur;
    m_matrixCur = MatrixStanza{};

    size_t n = line.words.size();
    size_t split = (n > 2) ? (n / 2) : ((n == 2) ? 1 : 0);
    for (size_t i = 0; i < n; ++i) {
        if (i < split) {
            if (!m_matrixCur.topRow.empty()) m_matrixCur.topRow += L" ";
            m_matrixCur.topRow += line.words[i].text;
        } else {
            if (!m_matrixCur.botRow.empty()) m_matrixCur.botRow += L" ";
            m_matrixCur.botRow += line.words[i].text;
        }
    }

    m_rngState ^= static_cast<uint32_t>(GetTickCount64() & 0xFFFFFFFFu) ^ (static_cast<uint32_t>(lineIdx + 1) * 2654435761u);
    int nextDir = static_cast<int>(rand01() * 4.0f) % 4;
    if (nextDir == m_matrixSwipeDir) nextDir = (nextDir + 1) % 4;
    m_matrixSwipeDir = nextDir;

    m_matrixMorph = 0.0f;
    m_matrixMorphVel = 0.0f;
}

void LiveLyricsRenderer::drawMatrixStyle(const LiveLyricsRenderParams& p, float dt, float visAlpha) {
    if (!m_matrixSubFmt || !m_matrixHeroFmt) return;
    const float sc = p.scale;
    const float cx = p.logW * 0.5f;
    const float cy = p.logH * 0.5f;

    const float k = 120.0f;
    const float c = 20.5f;
    m_matrixMorphVel += (k * (1.0f - m_matrixMorph) - c * m_matrixMorphVel) * dt;
    m_matrixMorph += m_matrixMorphVel * dt;
    float t = clampSafe(m_matrixMorph, 0.0f, 1.08f);

    float dirX = 0.0f, dirY = 0.0f;
    if (m_matrixSwipeDir == 0)      dirX = -1.0f;
    else if (m_matrixSwipeDir == 1) dirX =  1.0f;
    else if (m_matrixSwipeDir == 2) dirY = -1.0f;
    else                            dirY =  1.0f;

    float swipeDistX = p.logW * 0.42f;
    float swipeDistY = p.logH * 0.42f;
    float gridShiftX = dirX * (1.0f - t) * 85.0f;
    float gridShiftY = dirY * (1.0f - t) * 65.0f;

    if (visAlpha > 0.005f) {
        D2D1_GRADIENT_STOP stops[3] = {
            { 0.00f, D2D1::ColorF(0.84f, 0.78f, 0.96f, 0.94f * visAlpha) },
            { 0.55f, D2D1::ColorF(0.62f, 0.52f, 0.88f, 0.92f * visAlpha) },
            { 1.00f, D2D1::ColorF(0.32f, 0.22f, 0.62f, 0.96f * visAlpha) }
        };
        ComPtr<ID2D1GradientStopCollection> gsc;
        ComPtr<ID2D1RadialGradientBrush> gbr;
        if (SUCCEEDED(m_ctx->CreateGradientStopCollection(stops, 3, &gsc)) &&
            SUCCEEDED(m_ctx->CreateRadialGradientBrush(
                D2D1::RadialGradientBrushProperties({ cx, cy }, { 0.0f, 0.0f }, p.logW * 0.62f, p.logH * 0.62f),
                gsc.Get(), &gbr))) {
            m_ctx->FillRectangle(D2D1::RectF(0.0f, 0.0f, p.logW, p.logH), gbr.Get());
        }
    }

    auto warpFisheye = [&](float nx, float ny) -> D2D1_POINT_2F {
        float r2 = nx * nx + ny * ny;
        float factor = 1.0f + 0.24f * r2;
        return {
            cx + nx * factor * (p.logW * 0.52f) + gridShiftX,
            cy + ny * factor * (p.logH * 0.52f) + gridShiftY
        };
    };

    m_brush->SetColor(D2D1::ColorF(0.24f, 0.16f, 0.46f, 1.0f));
    m_brush->SetOpacity(0.22f * visAlpha);

    const int cols = 16;
    const int rows = 10;
    for (int col = 0; col <= cols; ++col) {
        float nx = -1.1f + (2.2f * static_cast<float>(col) / static_cast<float>(cols));
        ComPtr<ID2D1PathGeometry> gLine;
        ComPtr<ID2D1GeometrySink> sink;
        if (SUCCEEDED(m_factory->CreatePathGeometry(&gLine)) && SUCCEEDED(gLine->Open(&sink))) {
            sink->BeginFigure(warpFisheye(nx, -1.1f), D2D1_FIGURE_BEGIN_HOLLOW);
            for (int r = 1; r <= rows; ++r) {
                float ny = -1.1f + (2.2f * static_cast<float>(r) / static_cast<float>(rows));
                sink->AddLine(warpFisheye(nx, ny));
            }
            sink->EndFigure(D2D1_FIGURE_END_OPEN);
            sink->Close();
            m_ctx->DrawGeometry(gLine.Get(), m_brush.Get(), 1.1f);
        }
    }
    for (int r = 0; r <= rows; ++r) {
        float ny = -1.1f + (2.2f * static_cast<float>(r) / static_cast<float>(rows));
        ComPtr<ID2D1PathGeometry> gLine;
        ComPtr<ID2D1GeometrySink> sink;
        if (SUCCEEDED(m_factory->CreatePathGeometry(&gLine)) && SUCCEEDED(gLine->Open(&sink))) {
            sink->BeginFigure(warpFisheye(-1.1f, ny), D2D1_FIGURE_BEGIN_HOLLOW);
            for (int col = 1; col <= cols; ++col) {
                float nx = -1.1f + (2.2f * static_cast<float>(col) / static_cast<float>(cols));
                sink->AddLine(warpFisheye(nx, ny));
            }
            sink->EndFigure(D2D1_FIGURE_END_OPEN);
            sink->Close();
            m_ctx->DrawGeometry(gLine.Get(), m_brush.Get(), 1.1f);
        }
    }

    auto drawFixedStanza = [&](const MatrixStanza& st, float ox, float oy, float a) {
        if (a < 0.01f || (st.topRow.empty() && st.botRow.empty())) return;

        D2D1_MATRIX_3X2_F prev;
        m_ctx->GetTransform(&prev);
        m_ctx->SetTransform(
            D2D1::Matrix3x2F::Scale(sc, sc) *
            D2D1::Matrix3x2F::Translation(cx + ox, cy + oy) * prev);

        if (!st.topRow.empty()) {
            m_brush->SetColor(D2D1::ColorF(0.10f, 0.04f, 0.14f, 1.0f));
            m_brush->SetOpacity(a);
            m_ctx->DrawTextW(st.topRow.c_str(), static_cast<UINT32>(st.topRow.size()),
                             m_matrixSubFmt.Get(), D2D1::RectF(-560.0f, -110.0f, 560.0f, -18.0f),
                             m_brush.Get());
        }
        if (!st.botRow.empty()) {
            m_brush->SetColor(D2D1::ColorF(0.32f, 0.02f, 0.07f, 1.0f));
            m_brush->SetOpacity(a);
            float topY = st.topRow.empty() ? -58.0f : -16.0f;
            float botY = st.topRow.empty() ?  58.0f : 104.0f;
            m_ctx->DrawTextW(st.botRow.c_str(), static_cast<UINT32>(st.botRow.size()),
                             m_matrixHeroFmt.Get(), D2D1::RectF(-600.0f, topY, 600.0f, botY),
                             m_brush.Get());
        }
        m_ctx->SetTransform(prev);
    };

    float outAlpha = smoothstep01(1.0f - t * 1.25f) * visAlpha;
    drawFixedStanza(m_matrixPrev, dirX * t * swipeDistX, dirY * t * swipeDistY, outAlpha);

    float inAlpha = smoothstep01(t * 1.15f) * visAlpha;
    drawFixedStanza(m_matrixCur, -dirX * (1.0f - t) * swipeDistX, -dirY * (1.0f - t) * swipeDistY, inAlpha);
}

// ============================================================================
// Style 4: Constellation — Real constellations + multi-axis randomness
// ============================================================================
void LiveLyricsRenderer::drawConstellationStyle(const LiveLyricsRenderParams& p,
                                                const LyricsPalette& pal,
                                                const LyricLine& line,
                                                int lineIdx, int activeWordIdx,
                                                float dt, float visAlpha) {
    const float sc = p.scale;
    const float cx = p.logW * 0.5f;
    const float cy = p.logH * 0.49f;

    for (auto it = m_constFading.begin(); it != m_constFading.end(); ) {
        it->alpha = expSmooth(it->alpha, 0.0f, 8.0f, dt);
        if (it->alpha < 0.01f) it = m_constFading.erase(it);
        else ++it;
    }

    const bool isNewStanza = (lineIdx != m_lastConstLineIdx);
    bool startFreshBlock = (m_constBlockStartLine < 0) ||
                           (lineIdx < m_constBlockStartLine) ||
                           (lineIdx - m_constBlockStartLine >= 2) ||
                           (m_constellation.size() >= 11 && isNewStanza);
    if (startFreshBlock && !m_constellation.empty()) {
        m_constFading = std::move(m_constellation);
        m_constellation.clear();
        m_constPlan = RealConstellationPlan{};
        m_constBlockStartLine = lineIdx;
        m_reticleInit = false;
    }

    if (m_constellation.empty() && !m_constPlan.active) {
        buildRealConstellationPlan(p, lineIdx);
    }

    if (!line.words.empty()) {
        int clampedWord = clampSafe(activeWordIdx, 0, static_cast<int>(line.words.size()) - 1);
        const std::wstring& curWord = line.words[clampedWord].text;

        bool isNewWord = m_constellation.empty() ||
                         (m_constellation.back().lineIdx != lineIdx) ||
                         (m_lastWordIdx != clampedWord);
        if (isNewWord) {
            if (m_constellation.empty()) m_constBlockStartLine = lineIdx;

            m_rngState ^= static_cast<uint32_t>(GetTickCount64() & 0xFFFFFFFFu) ^ (static_cast<uint32_t>(clampedWord + 1) * 2654435761u);

            StarNode sn;
            sn.word = curWord;
            sn.lineIdx = lineIdx;
            sn.isEndWord = (clampedWord == static_cast<int>(line.words.size()) - 1);
            sn.isBigWord = isBigImpactWord(curWord);
            sn.lineDrawProg = 0.0f;
            sn.alpha = 0.0f;
            sn.currentScale = 1.12f;

            bool boldLabel = (sn.isEndWord || sn.isBigWord);
            sn.labelHalfW = std::max(36.0f, static_cast<float>(curWord.size()) * (boldLabel ? 12.0f : 7.5f) + 16.0f) * sc;
            sn.labelHalfH = (boldLabel ? 24.0f : 16.0f) * sc;
            sn.labelOffX  = 0.0f;
            float baseOffY = (boldLabel ? 32.0f : 22.0f) * sc;

            const float marginX = std::max(145.0f * sc, sn.labelHalfW + 32.0f * sc);
            const float marginY = std::max(135.0f * sc, sn.labelHalfH + 74.0f * sc);
            float minX = std::max(marginX, cx - std::min(p.logW * 0.40f, 470.0f * sc));
            float maxX = std::min(p.logW - marginX, cx + std::min(p.logW * 0.40f, 470.0f * sc));
            float minY = std::max(marginY, cy - std::min(p.logH * 0.34f, 260.0f * sc));
            float maxY = std::min(p.logH - marginY, cy + std::min(p.logH * 0.34f, 260.0f * sc));
            if (maxX < minX) { minX = cx; maxX = cx; }
            if (maxY < minY) { minY = cy; maxY = cy; }

            // If we have a real constellation template vertex ready, use it (with randomness)
            if (m_constPlan.active && m_constPlan.nextSlot < m_constPlan.plannedPts.size()) {
                size_t slot = m_constPlan.nextSlot++;
                D2D1_POINT_2F tplPt = m_constPlan.plannedPts[slot];
                int parentSlot = m_constPlan.plannedParents[slot];

                sn.x = clampSafe(tplPt.x, minX, maxX);
                sn.y = clampSafe(tplPt.y, minY, maxY);

                // Connect to real constellation parent node when available; if starting a new stanza
                // mid-constellation, link smoothly from the previous star to keep the chain continuous
                if (m_constellation.empty()) {
                    sn.prevNodeIdx = -1;
                } else if (parentSlot >= 0 && parentSlot < static_cast<int>(m_constellation.size()) && !isNewStanza) {
                    sn.prevNodeIdx = parentSlot;
                } else {
                    sn.prevNodeIdx = static_cast<int>(m_constellation.size()) - 1;
                }

                // Randomize label side (above or below) so text stays clear of edges
                sn.labelOffY = (rand01() < 0.5f) ? baseOffY : -baseOffY;
                if (sn.prevNodeIdx >= 0) {
                    const auto& anchorStar = m_constellation[sn.prevNodeIdx];
                    if (sn.y < anchorStar.y) sn.labelOffY = -baseOffY;
                    else sn.labelOffY = baseOffY;
                }
            } else if (m_constellation.empty()) {
                float bestX = randRange(minX, maxX);
                float bestY = randRange(minY, maxY);
                float bestOffY = (rand01() < 0.5f) ? baseOffY : -baseOffY;
                float bestScore = -1e9f;

                for (int attempt = 0; attempt < 36; ++attempt) {
                    float candX = randRange(minX, maxX);
                    float candY = randRange(minY, maxY);
                    for (int side = 0; side < 2; ++side) {
                        float candOffY = (side == 0) ? baseOffY : -baseOffY;
                        float candLblY = candY + candOffY;
                        float pen = 0.0f;
                        float minDist = 1e9f;

                        for (size_t k = 0; k < m_constellation.size(); ++k) {
                            const auto& ex = m_constellation[k];
                            float sd = std::hypot(candX - ex.x, candY - ex.y);
                            minDist = std::min(minDist, sd);
                            if (sd < 120.0f * sc) pen += 6000.0f;
                            if (boxesOverlap(candX, candLblY, sn.labelHalfW + 10.0f * sc, sn.labelHalfH + 8.0f * sc,
                                             ex.x + ex.labelOffX, ex.y + ex.labelOffY,
                                             ex.labelHalfW + 10.0f * sc, ex.labelHalfH + 8.0f * sc)) {
                                pen += 9000.0f;
                            }
                            if (boxesOverlap(candX, candY, 28.0f * sc, 28.0f * sc,
                                             ex.x + ex.labelOffX, ex.y + ex.labelOffY,
                                             ex.labelHalfW + 8.0f * sc, ex.labelHalfH + 8.0f * sc)) {
                                pen += 7000.0f;
                            }
                            if (k + 1 < m_constellation.size()) {
                                D2D1_POINT_2F eA = { m_constellation[k].x, m_constellation[k].y };
                                D2D1_POINT_2F eB = { m_constellation[k + 1].x, m_constellation[k + 1].y };
                                if (pointToSegmentDist({ candX, candY }, eA, eB) < 48.0f * sc) pen += 7000.0f;
                                if (segmentHitsRect(eA, eB, candX, candLblY,
                                                    sn.labelHalfW + 8.0f * sc, sn.labelHalfH + 6.0f * sc)) {
                                    pen += 7000.0f;
                                }
                            }
                        }

                        float score = minDist + randRange(0.0f, 80.0f) - pen;
                        if (score > bestScore) {
                            bestScore = score;
                            bestX = candX;
                            bestY = candY;
                            bestOffY = candOffY;
                        }
                    }
                }

                sn.x = bestX;
                sn.y = bestY;
                sn.prevNodeIdx = -1;
                sn.labelOffY = bestOffY;
            } else {
                const auto& prev = m_constellation.back();
                sn.prevNodeIdx = static_cast<int>(m_constellation.size()) - 1;

                float prevDirX = 0.0f, prevDirY = 0.0f;
                bool hasPrevDir = false;
                if (m_constellation.size() >= 2) {
                    const auto& pp = m_constellation[m_constellation.size() - 2];
                    float ddx = prev.x - pp.x;
                    float ddy = prev.y - pp.y;
                    float len = std::hypot(ddx, ddy);
                    if (len > 1.0f) {
                        prevDirX = ddx / len;
                        prevDirY = ddy / len;
                        hasPrevDir = true;
                    }
                }

                float bestX = randRange(minX, maxX);
                float bestY = randRange(minY, maxY);
                float bestOffY = baseOffY;
                float bestPenalty = 1e9f;
                float bestScore = -1e9f;

                for (int attempt = 0; attempt < 84; ++attempt) {
                    float candX = 0.0f, candY = 0.0f;
                    if (isNewStanza && attempt < 42) {
                        candX = randRange(minX, maxX);
                        candY = randRange(minY, maxY);
                    } else {
                        float ang = randRange(0.0f, 2.0f * kPi);
                        float dist = randRange(125.0f, 285.0f) * sc;
                        candX = prev.x + std::cos(ang) * dist;
                        candY = prev.y + std::sin(ang) * dist;
                    }

                    if (candX < minX || candX > maxX || candY < minY || candY > maxY) {
                        continue;
                    }

                    D2D1_POINT_2F segA = { prev.x, prev.y };
                    D2D1_POINT_2F segB = { candX, candY };
                    float segLen = std::hypot(segB.x - segA.x, segB.y - segA.y);
                    if (segLen < 110.0f * sc) continue;

                    float basePen = 0.0f;

                    if (hasPrevDir) {
                        float uX = (candX - prev.x) / segLen;
                        float uY = (candY - prev.y) / segLen;
                        float dot = uX * prevDirX + uY * prevDirY;
                        if (std::fabs(dot) > 0.86f) {
                            basePen += 12000.0f;
                        }
                    }

                    for (size_t k = 0; k + 2 < m_constellation.size(); ++k) {
                        D2D1_POINT_2F eA = { m_constellation[k].x, m_constellation[k].y };
                        D2D1_POINT_2F eB = { m_constellation[k + 1].x, m_constellation[k + 1].y };
                        if (segmentsIntersect(segA, segB, eA, eB)) {
                            basePen += 15000.0f;
                        }
                    }

                    if (segmentHitsRect(segA, segB,
                                        prev.x + prev.labelOffX, prev.y + prev.labelOffY,
                                        prev.labelHalfW + 10.0f * sc, prev.labelHalfH + 8.0f * sc)) {
                        basePen += 8000.0f;
                    }

                    float minStarDist = 1e9f;
                    for (size_t k = 0; k < m_constellation.size(); ++k) {
                        const auto& ex = m_constellation[k];
                        float sd = std::hypot(candX - ex.x, candY - ex.y);
                        minStarDist = std::min(minStarDist, sd);
                        if (sd < 120.0f * sc) basePen += 6000.0f;

                        if (boxesOverlap(candX, candY, 28.0f * sc, 28.0f * sc,
                                         ex.x + ex.labelOffX, ex.y + ex.labelOffY,
                                         ex.labelHalfW + 8.0f * sc, ex.labelHalfH + 8.0f * sc)) {
                            basePen += 7000.0f;
                        }

                        if (k + 1 < m_constellation.size()) {
                            if (pointToSegmentDist({ ex.x, ex.y }, segA, segB) < 48.0f * sc) {
                                basePen += 7000.0f;
                            }
                            if (segmentHitsRect(segA, segB,
                                                ex.x + ex.labelOffX, ex.y + ex.labelOffY,
                                                ex.labelHalfW + 10.0f * sc, ex.labelHalfH + 8.0f * sc)) {
                                basePen += 7000.0f;
                            }
                            D2D1_POINT_2F eA = { m_constellation[k].x, m_constellation[k].y };
                            D2D1_POINT_2F eB = { m_constellation[k + 1].x, m_constellation[k + 1].y };
                            if (pointToSegmentDist(segB, eA, eB) < 48.0f * sc) {
                                basePen += 7000.0f;
                            }
                        }
                    }

                    for (int side = 0; side < 2; ++side) {
                        float candOffY = (side == 0) ? baseOffY : -baseOffY;
                        float candLblY = candY + candOffY;
                        float pen = basePen;

                        if (segmentHitsRect(segA, segB, candX, candLblY,
                                            sn.labelHalfW + 8.0f * sc, sn.labelHalfH + 6.0f * sc)) {
                            pen += 8000.0f;
                        }

                        for (size_t k = 0; k < m_constellation.size(); ++k) {
                            const auto& ex = m_constellation[k];
                            if (boxesOverlap(candX, candLblY, sn.labelHalfW + 10.0f * sc, sn.labelHalfH + 8.0f * sc,
                                             ex.x + ex.labelOffX, ex.y + ex.labelOffY,
                                             ex.labelHalfW + 10.0f * sc, ex.labelHalfH + 8.0f * sc)) {
                                pen += 9000.0f;
                            }
                            if (k + 1 < m_constellation.size()) {
                                D2D1_POINT_2F eA = { m_constellation[k].x, m_constellation[k].y };
                                D2D1_POINT_2F eB = { m_constellation[k + 1].x, m_constellation[k + 1].y };
                                if (segmentHitsRect(eA, eB, candX, candLblY,
                                                    sn.labelHalfW + 8.0f * sc, sn.labelHalfH + 6.0f * sc)) {
                                    pen += 7000.0f;
                                }
                            }
                        }

                        float score = minStarDist + randRange(0.0f, 35.0f) - pen;
                        if (score > bestScore) {
                            bestScore = score;
                            bestPenalty = pen;
                            bestX = candX;
                            bestY = candY;
                            bestOffY = candOffY;
                        }
                    }
                    if (bestPenalty < 1.0f && attempt >= 16) break;
                }

                if (bestPenalty >= 5000.0f && m_constellation.size() >= 3) {
                    m_constFading = std::move(m_constellation);
                    m_constellation.clear();
                    m_constPlan = RealConstellationPlan{};
                    m_constBlockStartLine = lineIdx;
                    m_reticleInit = false;
                    sn.x = randRange(minX, maxX);
                    sn.y = randRange(minY, maxY);
                    sn.prevNodeIdx = -1;
                    sn.labelOffY = (rand01() < 0.5f) ? baseOffY : -baseOffY;
                } else {
                    sn.x = bestX;
                    sn.y = bestY;
                    sn.labelOffY = bestOffY;
                }
            }
            m_lastConstLineIdx = lineIdx;
            m_constellation.push_back(std::move(sn));
        }
    }

    auto drawConstellationGraph = [&](std::vector<StarNode>& list, bool isLive) {
        if (list.empty()) return;

        for (size_t i = 0; i < list.size(); ++i) {
            const auto& bNode = list[i];
            int pIdx = (bNode.prevNodeIdx >= 0 && bNode.prevNodeIdx < static_cast<int>(i))
                ? bNode.prevNodeIdx
                : (i > 0 ? static_cast<int>(i - 1) : -1);
            if (pIdx < 0) continue;

            const auto& aNode = list[static_cast<size_t>(pIdx)];
            float prog = isLive ? bNode.lineDrawProg : 1.0f;
            float segA = std::min(aNode.alpha, bNode.alpha) * 0.72f * visAlpha;
            if (segA < 0.01f || prog < 0.01f) continue;

            float ex = aNode.x + (bNode.x - aNode.x) * prog;
            float ey = aNode.y + (bNode.y - aNode.y) * prog;
            m_brush->SetColor(pal.lineCore);
            m_brush->SetOpacity(segA);
            m_ctx->DrawLine({ aNode.x, aNode.y }, { ex, ey }, m_brush.Get(), 1.15f * sc, m_roundStroke.Get());
        }

        size_t pastCount = isLive ? (list.size() - 1) : list.size();
        for (size_t i = 0; i < pastCount; ++i) {
            const auto& node = list[i];
            float a = node.alpha * visAlpha * (node.isEndWord || node.isBigWord ? 0.92f : 0.72f);
            if (a < 0.01f) continue;

            drawFourPointStar(node.x, node.y, (node.isEndWord ? 6.5f : 5.0f) * sc, 1.4f * sc, pal.starAccent, a);

            IDWriteTextFormat* fmt = (node.isEndWord || node.isBigWord) ? m_constBoldFmt.Get() : m_constSmallFmt.Get();
            if (!fmt) continue;

            float ws = sc * node.currentScale;
            D2D1_MATRIX_3X2_F prev;
            m_ctx->GetTransform(&prev);
            m_ctx->SetTransform(
                D2D1::Matrix3x2F::Scale(ws, ws) *
                D2D1::Matrix3x2F::Translation(node.x + node.labelOffX, node.y + node.labelOffY) * prev);

            m_brush->SetColor((node.isEndWord || node.isBigWord) ? pal.heroText : pal.mutedText);
            m_brush->SetOpacity(a);
            m_ctx->DrawTextW(node.word.c_str(), static_cast<UINT32>(node.word.size()),
                             fmt, D2D1::RectF(-180.0f, -22.0f, 180.0f, 22.0f), m_brush.Get());
            m_ctx->SetTransform(prev);
        }
    };

    for (size_t i = 0; i < m_constellation.size(); ++i) {
        auto& node = m_constellation[i];
        bool isHero = (i + 1 == m_constellation.size());
        node.alpha = expSmooth(node.alpha, 1.0f, 11.0f, dt);
        node.lineDrawProg = expSmooth(node.lineDrawProg, 1.0f, 13.0f, dt);

        float targetSc = isHero
            ? (node.isEndWord ? 1.20f : (node.isBigWord ? 1.06f : 0.96f))
            : (node.isEndWord ? 1.04f : (node.isBigWord ? 0.86f : 0.95f));
        node.currentScale = expSmooth(node.currentScale, targetSc, 8.5f, dt);
    }

    drawConstellationGraph(m_constFading, false);
    drawConstellationGraph(m_constellation, true);

    if (m_constellation.empty()) return;

    const auto& hero = m_constellation.back();
    if (!m_reticleInit) {
        m_reticleX = hero.x;
        m_reticleY = hero.y;
        m_reticleInit = true;
    } else {
        m_reticleX = expSmooth(m_reticleX, hero.x, 12.0f, dt);
        m_reticleY = expSmooth(m_reticleY, hero.y, 12.0f, dt);
    }

    float retR = 20.0f * sc;
    float fade = hero.alpha * visAlpha;

    D2D1_GRADIENT_STOP stops[2] = {
        { 0.0f, D2D1::ColorF(pal.starBloom.r, pal.starBloom.g, pal.starBloom.b, 0.36f * fade) },
        { 1.0f, D2D1::ColorF(pal.starBloom.r, pal.starBloom.g, pal.starBloom.b, 0.0f) }
    };
    ComPtr<ID2D1GradientStopCollection> scCol;
    ComPtr<ID2D1RadialGradientBrush> br;
    if (SUCCEEDED(m_ctx->CreateGradientStopCollection(stops, 2, &scCol)) &&
        SUCCEEDED(m_ctx->CreateRadialGradientBrush(
            D2D1::RadialGradientBrushProperties({ m_reticleX, m_reticleY }, { 0.0f, 0.0f }, retR * 2.4f, retR * 2.4f),
            scCol.Get(), &br))) {
        m_ctx->FillEllipse(D2D1::Ellipse({ m_reticleX, m_reticleY }, retR * 2.4f, retR * 2.4f), br.Get());
    }

    m_brush->SetColor(pal.lineCore);
    m_brush->SetOpacity(0.80f * fade);
    m_ctx->DrawEllipse(D2D1::Ellipse({ m_reticleX, m_reticleY }, retR, retR), m_brush.Get(), 1.2f * sc);
    m_ctx->DrawLine({ m_reticleX - retR * 1.65f, m_reticleY }, { m_reticleX + retR * 1.65f, m_reticleY }, m_brush.Get(), 0.9f * sc);
    m_ctx->DrawLine({ m_reticleX, m_reticleY - retR * 1.65f }, { m_reticleX, m_reticleY + retR * 1.65f }, m_brush.Get(), 0.9f * sc);

    drawFourPointStar(m_reticleX, m_reticleY, retR * 0.72f, 2.2f * sc, pal.starCore, fade);

    if (m_constActiveFmt) {
        D2D1_MATRIX_3X2_F prev;
        m_ctx->GetTransform(&prev);
        float ws = sc * hero.currentScale;
        float heroOffY = (hero.labelOffY < 0.0f) ? -(retR + 30.0f * sc) : (retR + 30.0f * sc);
        m_ctx->SetTransform(
            D2D1::Matrix3x2F::Scale(ws, ws) *
            D2D1::Matrix3x2F::Translation(hero.x, hero.y + heroOffY) * prev);

        m_brush->SetColor(pal.heroText);
        m_brush->SetOpacity(fade);
        m_ctx->DrawTextW(hero.word.c_str(), static_cast<UINT32>(hero.word.size()),
                         m_constActiveFmt.Get(), D2D1::RectF(-260.0f, -32.0f, 260.0f, 32.0f),
                         m_brush.Get());
        m_ctx->SetTransform(prev);
    }
}

void LiveLyricsRenderer::drawStatusFallback(const LiveLyricsRenderParams& p,
                                            const wchar_t* headline, const wchar_t* sub) {
    if (!m_statusTitleFmt || !m_statusSubFmt) return;
    float cx = p.logW * 0.5f;
    float cy = p.logH * 0.48f;

    m_brush->SetColor(D2D1::ColorF(0.92f, 0.94f, 0.98f, 1.0f));
    m_brush->SetOpacity(0.85f * p.alpha);
    m_ctx->DrawTextW(headline, static_cast<UINT32>(std::wcslen(headline)),
                     m_statusTitleFmt.Get(),
                     D2D1::RectF(cx - 320.0f, cy - 22.0f, cx + 320.0f, cy + 12.0f),
                     m_brush.Get());

    m_brush->SetColor(D2D1::ColorF(0.62f, 0.66f, 0.76f, 1.0f));
    m_brush->SetOpacity(0.75f * p.alpha);
    m_ctx->DrawTextW(sub, static_cast<UINT32>(std::wcslen(sub)),
                     m_statusSubFmt.Get(),
                     D2D1::RectF(cx - 320.0f, cy + 14.0f, cx + 320.0f, cy + 40.0f),
                     m_brush.Get());
}

void LiveLyricsRenderer::render(const LiveLyricsRenderParams& p, const LyricsSnapshot& lyrics) {
    if (!m_ctx || !m_brush || p.alpha < 0.005f) return;

    const float dt = clampSafe(p.dt, 0.0005f, 0.05f);

    if (lyrics.trackKey != m_lastTrackKey || p.style != m_lastStyle) {
        m_lastTrackKey = lyrics.trackKey;
        m_lastStyle = p.style;
        m_lastLineIdx = -1;
        m_lastWordIdx = -1;
        m_constBlockStartLine = -1;
        m_lastConstLineIdx = -1;
        m_constPlan = RealConstellationPlan{};
        m_nodeStarInit = false;
        m_reticleInit = false;
        m_driftInit = false;
        m_driftCamS = 0.0f;
        m_driftCamVel = 0.0f;
        m_nodeCur = NodeGroup{};
        m_nodeExiting = NodeGroup{};
        m_edWords.clear();
        m_edExiting.clear();
        m_constellation.clear();
        m_constFading.clear();
        m_matrixCur = MatrixStanza{};
        m_matrixPrev = MatrixStanza{};
        m_matrixMorph = 1.0f;
    }

    if (p.backdrop && p.style != LiveLyricsStyle::Matrix) {
        m_brush->SetColor(D2D1::ColorF(0.015f, 0.015f, 0.020f, 1.0f));
        m_brush->SetOpacity(0.82f * p.alpha);
        m_ctx->FillRectangle(D2D1::RectF(0.0f, 0.0f, p.logW, p.logH), m_brush.Get());
    }

    if (!p.hasMedia) {
        drawStatusFallback(p, L"Live Lyrics Mode", L"Play a song in Spotify, VLC, or Windows Media Player");
        return;
    }
    if (lyrics.isLoading) {
        drawStatusFallback(p, p.trackTitle.c_str(), L"Fetching synced lyrics...");
        return;
    }
    if (!lyrics.valid || lyrics.lines.empty()) {
        drawStatusFallback(p, p.trackTitle.c_str(), L"No synced lyrics found for this track");
        return;
    }

    int64_t tMs = p.positionMs + p.offsetMs;
    if (tMs < lyrics.lines[0].startMs - 150) {
        drawStatusFallback(p, p.trackTitle.c_str(), p.trackArtist.c_str());
        return;
    }

    int lineIdx = 0;
    for (size_t i = 0; i < lyrics.lines.size(); ++i) {
        if (tMs >= lyrics.lines[i].startMs) {
            lineIdx = static_cast<int>(i);
        } else {
            break;
        }
    }

    const auto& line = lyrics.lines[lineIdx];
    int wordIdx = 0;
    for (size_t w = 0; w < line.words.size(); ++w) {
        if (tMs >= line.words[w].startMs) {
            wordIdx = static_cast<int>(w);
        } else {
            break;
        }
    }

    float lineSpan = static_cast<float>(std::max<int64_t>(350, line.endMs - line.startMs));
    float lineProg = clampSafe(static_cast<float>(tMs - line.startMs) / lineSpan, 0.0f, 1.0f);

    if (lineIdx != m_lastLineIdx) {
        m_lastLineIdx = lineIdx;
        if (p.style == LiveLyricsStyle::Node)           spawnNodeLine(p, line, lineIdx);
        else if (p.style == LiveLyricsStyle::Editorial) spawnEditorialLine(p, line, lineIdx);
        else if (p.style == LiveLyricsStyle::Matrix)    spawnMatrixLine(line, lineIdx);
    }

    const LyricsPalette pal = resolvePalette(p);
    const float visAlpha = p.alpha;

    switch (p.style) {
    case LiveLyricsStyle::Drift:         drawDriftStyle(p, pal, lyrics, lineIdx, lineProg, dt, visAlpha);       break;
    case LiveLyricsStyle::Editorial:     drawEditorialStyle(p, dt, wordIdx, visAlpha);                          break;
    case LiveLyricsStyle::Matrix:        drawMatrixStyle(p, dt, visAlpha);                                      break;
    case LiveLyricsStyle::Constellation: drawConstellationStyle(p, pal, line, lineIdx, wordIdx, dt, visAlpha);  break;
    default:                             drawNodeStyle(p, pal, dt, wordIdx, visAlpha);                          break;
    }

    m_lastWordIdx = wordIdx;
}

void LiveLyricsRenderer::shutdown() {
    m_constFading.clear();
    m_constellation.clear();
    m_constPlan = RealConstellationPlan{};
    m_edExiting.clear();
    m_edWords.clear();
    m_nodeExiting = NodeGroup{};
    m_nodeCur = NodeGroup{};
    m_statusSubFmt.Reset();
    m_statusTitleFmt.Reset();
    m_constActiveFmt.Reset();
    m_constBoldFmt.Reset();
    m_constSmallFmt.Reset();
    m_matrixHeroFmt.Reset();
    m_matrixSubFmt.Reset();
    m_editorialFmt.Reset();
    m_driftBoldFmt.Reset();
    m_driftRegularFmt.Reset();
    m_driftItalicFmt.Reset();
    m_didotItalicFmt.Reset();
    m_optimaFmt.Reset();
    m_roundStroke.Reset();
    m_brush.Reset();
    m_dwrite = nullptr;
    m_ctx = nullptr;
    m_factory = nullptr;
}