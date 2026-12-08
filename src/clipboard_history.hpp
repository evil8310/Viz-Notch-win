#pragma once
#include <windows.h>
#include <cstdint>
#include <string>
#include <vector>

struct ClipboardItem {
    uint64_t id = 0;
    std::wstring fullText;
    std::wstring preview;
    std::wstring timeLabel;
    bool pinned = false;
    size_t charCount = 0;
};

struct ClipboardSnapshot {
    std::vector<ClipboardItem> items;
    size_t totalCaptured = 0;
};

class ClipboardHistory {
public:
    bool initialize(HWND hwnd);
    void shutdown();

    // Call from WndProc on WM_CLIPBOARDUPDATE. Returns true if history changed.
    bool onClipboardUpdate();

    // Copies the item at index back to the Windows clipboard. Returns true on success.
    bool copyItemToClipboard(size_t index);

    void togglePin(size_t index);
    void removeItem(size_t index);
    void clearUnpinned();

    ClipboardSnapshot getSnapshot() const;

private:
    static std::wstring makePreview(const std::wstring& text, size_t maxChars = 64);
    static std::wstring currentTimeLabel();
    void sortPinnedFirst();
    void trimToLimit();

    HWND m_hwnd = nullptr;
    bool m_listening = false;
    bool m_ignoreNextUpdate = false;
    uint64_t m_nextId = 1;
    size_t m_totalCaptured = 0;
    std::vector<ClipboardItem> m_items;
};