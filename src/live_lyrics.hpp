#pragma once
#include <windows.h>
#include <d2d1_1.h>
#include <dwrite.h>
#include <wrl/client.h>
#include <cstdint>
#include <string>
#include <vector>
#include "lyrics_service.hpp"

enum class LiveLyricsStyle : int {
    Node          = 0, // Open orbital Bezier arc, 8-pt climax star, Optima & Didot-Italic
    Drift         = 1, // 3D Starline journey with sculpted stars & split-lyric editorial serif
    Editorial     = 2, // Vocal-locked AMV kinetic poster typography + context emojis
    Matrix        = 3, // Fixed stanza over fisheye grid with random directional whip-swipes
    Constellation = 4  // Real constellations + multi-axis randomness with bold end & big words
};

struct LiveLyricsRenderParams {
    LiveLyricsStyle style = LiveLyricsStyle::Node;
    int colorTheme = 0; // 0=Signature, 1=Album Art, 2=Celestial Gold, 3=Midnight Ice, 4=Nebula Rose, 5=Emerald Aurora, 6=Solar Ember, 7=Amethyst Void
    float logW = 1920.0f;
    float logH = 1080.0f;
    float scale = 1.0f;
    float alpha = 1.0f;
    bool backdrop = true;

    D2D1_COLOR_F primary   = D2D1::ColorF(0.36f, 0.24f, 0.96f, 1.0f);
    D2D1_COLOR_F secondary = D2D1::ColorF(0.10f, 0.78f, 0.98f, 1.0f);

    bool hasMedia = false;
    bool isPlaying = false;
    std::wstring trackTitle;
    std::wstring trackArtist;
    int64_t positionMs = 0;
    int64_t offsetMs = 0;

    // Kept for caller compatibility; intentionally unused (no beat reactivity on lyrics)
    float bass = 0.0f;
    float energy = 0.0f;
    float beat = 0.0f;

    float animTime = 0.0f;
    float dt = 0.016f;
};

class LiveLyricsRenderer {
public:
    bool initialize(ID2D1Factory* factory, ID2D1DeviceContext* ctx, IDWriteFactory* dwrite);
    void render(const LiveLyricsRenderParams& p, const LyricsSnapshot& lyrics);
    void shutdown();

    static const wchar_t* styleName(int index);
    static const wchar_t* colorThemeName(int index);

private:
    struct LyricsPalette {
        D2D1_COLOR_F starBloom;
        D2D1_COLOR_F starCore;
        D2D1_COLOR_F starAccent;
        D2D1_COLOR_F lineGlow;
        D2D1_COLOR_F lineCore;
        D2D1_COLOR_F heroText;
        D2D1_COLOR_F mutedText;
    };

    struct NodeWord {
        std::wstring text;
        float x = 0.0f;
        float y = 0.0f;
        float labelOffX = 0.0f;
        float labelOffY = -36.0f;
        float sizeScale = 1.0f;
        float alpha = 0.0f;
        float activeBlend = 0.0f;
        bool isHero = false;
    };

    struct NodeGroup {
        std::vector<NodeWord> words;
        D2D1_POINT_2F tailPt{};
        bool hasTail = false;
    };

    struct EditorialWord {
        std::wstring text;
        std::wstring emoji;
        float x = 0.0f, y = 0.0f;
        float vx = 0.0f, vy = 0.0f;
        float targetX = 0.0f, targetY = 0.0f;
        float exitVx = 0.0f, exitVy = 0.0f;
        float sizeScale = 1.0f;
        float angleDeg = 0.0f;
        float alpha = 0.0f;
        float activeBlend = 0.0f;
        bool revealed = false;
        int colorVariant = 0;
    };

    struct MatrixStanza {
        std::wstring topRow;
        std::wstring botRow;
    };

    struct StarNode {
        std::wstring word;
        int lineIdx = -1;
        int prevNodeIdx = -1; // Connects to real constellation link when available, else sequential
        float x = 0.0f;
        float y = 0.0f;
        float labelOffX = 0.0f;
        float labelOffY = 22.0f;
        float labelHalfW = 40.0f;
        float labelHalfH = 16.0f;
        float lineDrawProg = 0.0f;
        float alpha = 0.0f;
        float currentScale = 1.0f;
        bool isEndWord = false;
        bool isBigWord = false;
    };

    struct RealConstellationPlan {
        int templateIdx = -1;
        bool active = false;
        std::vector<D2D1_POINT_2F> plannedPts;
        std::vector<int> plannedParents; // -1 for root, otherwise index in plannedPts
        size_t nextSlot = 0;
    };

    float rand01();
    float randRange(float lo, float hi);
    LyricsPalette resolvePalette(const LiveLyricsRenderParams& p) const;

    void buildRealConstellationPlan(const LiveLyricsRenderParams& p, int lineIdx);
    void spawnNodeLine(const LiveLyricsRenderParams& p, const LyricLine& line, int lineIdx);
    void spawnEditorialLine(const LiveLyricsRenderParams& p, const LyricLine& line, int lineIdx);
    void spawnMatrixLine(const LyricLine& line, int lineIdx);

    void drawSmoothSpline(const std::vector<D2D1_POINT_2F>& pts, D2D1_COLOR_F glowCol,
                          D2D1_COLOR_F coreCol, float glowW, float coreW, float alpha);
    void drawFourPointStar(float cx, float cy, float outerR, float innerR,
                           D2D1_COLOR_F col, float alpha);
    void drawEightPointStar(float cx, float cy, float outerR,
                            D2D1_COLOR_F bloomCol, D2D1_COLOR_F accentCol, float alpha);

    void drawNodeStyle(const LiveLyricsRenderParams& p, const LyricsPalette& pal,
                       float dt, int activeWordIdx, float visAlpha);
    void drawDriftStyle(const LiveLyricsRenderParams& p, const LyricsPalette& pal,
                        const LyricsSnapshot& lyrics, int lineIdx, float lineProg,
                        float dt, float visAlpha);
    void drawEditorialStyle(const LiveLyricsRenderParams& p, float dt, int activeWordIdx, float visAlpha);
    void drawMatrixStyle(const LiveLyricsRenderParams& p, float dt, float visAlpha);
    void drawConstellationStyle(const LiveLyricsRenderParams& p, const LyricsPalette& pal,
                                const LyricLine& line, int lineIdx, int activeWordIdx,
                                float dt, float visAlpha);
    void drawStatusFallback(const LiveLyricsRenderParams& p, const wchar_t* headline, const wchar_t* sub);

    ID2D1Factory* m_factory = nullptr;
    ID2D1DeviceContext* m_ctx = nullptr;
    IDWriteFactory* m_dwrite = nullptr;

    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> m_brush;
    Microsoft::WRL::ComPtr<ID2D1StrokeStyle> m_roundStroke;

    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_optimaFmt;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_didotItalicFmt;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_driftItalicFmt;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_driftRegularFmt;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_driftBoldFmt;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_editorialFmt;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_matrixSubFmt;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_matrixHeroFmt;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_constSmallFmt;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_constBoldFmt;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_constActiveFmt;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_statusTitleFmt;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_statusSubFmt;

    uint32_t m_rngState = 0xA341316Cu;
    std::wstring m_lastTrackKey;
    LiveLyricsStyle m_lastStyle = LiveLyricsStyle::Node;
    int m_lastLineIdx = -1;
    int m_lastWordIdx = -1;

    // Style 0: Node (Open orbital Bezier structure)
    NodeGroup m_nodeCur;
    NodeGroup m_nodeExiting;
    float m_nodeStarX = 960.0f;
    float m_nodeStarY = 540.0f;
    bool m_nodeStarInit = false;

    // Style 1: Drift (3D Starline Journey)
    float m_driftCamS = 0.0f;
    float m_driftCamVel = 0.0f;
    bool m_driftInit = false;

    // Style 2: Editorial
    std::vector<EditorialWord> m_edWords;
    std::vector<EditorialWord> m_edExiting;
    float m_edCamScale = 1.0f;
    float m_edCamX = 0.0f;
    float m_edCamY = 0.0f;

    // Style 3: Matrix
    MatrixStanza m_matrixCur;
    MatrixStanza m_matrixPrev;
    int m_matrixSwipeDir = 0;
    float m_matrixMorph = 1.0f;
    float m_matrixMorphVel = 0.0f;

    // Style 4: Constellation
    std::vector<StarNode> m_constellation;
    std::vector<StarNode> m_constFading;
    RealConstellationPlan m_constPlan;
    int m_lastConstTemplate = -1;
    int m_constBlockStartLine = -1;
    int m_lastConstLineIdx = -1;
    float m_reticleX = 960.0f;
    float m_reticleY = 540.0f;
    bool m_reticleInit = false;
};