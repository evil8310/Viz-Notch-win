#pragma once
#include <windows.h>

enum class TaskbarMode : int {
    Off = 0,
    Clear = 1,
    Blur = 2,
    AlbumTint = 3
};

class TaskbarStyler {
public:
    bool initialize();
    void apply(TaskbarMode mode, float accentR, float accentG, float accentB, bool hasMedia);
    void restore();

private:
    struct AccentPolicy {
        int accentState;
        int accentFlags;
        DWORD gradientColor; // 0xAABBGGRR
        int animationId;
    };

    struct WindowCompositionAttribData {
        int attrib;
        void* pvData;
        size_t cbData;
    };

    using SetWindowCompositionAttributeFn = BOOL(WINAPI*)(HWND, WindowCompositionAttribData*);

    void applyPolicyToAllTaskbars(const AccentPolicy& policy);

    SetWindowCompositionAttributeFn m_setWca = nullptr;
    bool m_isModified = false;
};