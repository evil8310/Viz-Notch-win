#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "clipboard_history.hpp"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <cwctype>

namespace {
    constexpr size_t kMaxHistoryItems = 15;
    constexpr size_t kMaxClipChars = 32768; // ~64 KB UTF-16 cap per entry

    bool openClipboardWithRetry(HWND hwnd) {
        for (int attempt = 0; attempt < 3; ++attempt) {
            if (OpenClipboard(hwnd)) return true;
            Sleep(5);
        }
        return false;
    }
}

bool ClipboardHistory::initialize(HWND hwnd) {
    if (!hwnd) return false;
    if (m_listening && m_hwnd == hwnd) return true;
    shutdown();

    m_hwnd = hwnd;
    m_listening = (AddClipboardFormatListener(m_hwnd) == TRUE);
    if (m_listening) {
        onClipboardUpdate(); // Seed with whatever text is currently on the clipboard
    }
    return m_listening;
}

void ClipboardHistory::shutdown() {
    if (m_listening && m_hwnd && IsWindow(m_hwnd)) {
        RemoveClipboardFormatListener(m_hwnd);
    }
    m_listening = false;
    m_hwnd = nullptr;
}

std::wstring ClipboardHistory::currentTimeLabel() {
    SYSTEMTIME st = {};
    GetLocalTime(&st);
    int h = st.wHour % 12;
    if (h == 0) h = 12;
    wchar_t buf[16] = {};
    std::swprintf(buf, ARRAYSIZE(buf), L"%d:%02d%s", h, st.wMinute, (st.wHour < 12) ? L"a" : L"p");
    return buf;
}

std::wstring ClipboardHistory::makePreview(const std::wstring& text, size_t maxChars) {
    std::wstring out;
    out.reserve(std::min(text.size(), maxChars + 4));

    bool prevSpace = true; // Trim leading whitespace
    for (wchar_t ch : text) {
        if (ch == L'\r' || ch == L'\n' || ch == L'\t' || std::iswspace(ch)) {
            if (!prevSpace) {
                out.push_back(L' ');
                prevSpace = true;
            }
        } else {
            out.push_back(ch);
            prevSpace = false;
        }
        if (out.size() >= maxChars) break;
    }

    while (!out.empty() && out.back() == L' ') {
        out.pop_back();
    }
    return out;
}

void ClipboardHistory::sortPinnedFirst() {
    std::stable_partition(m_items.begin(), m_items.end(),
                          [](const ClipboardItem& it) { return it.pinned; });
}

void ClipboardHistory::trimToLimit() {
    while (m_items.size() > kMaxHistoryItems) {
        // Evict the oldest unpinned entry first
        auto it = std::find_if(m_items.rbegin(), m_items.rend(),
                               [](const ClipboardItem& item) { return !item.pinned; });
        if (it != m_items.rend()) {
            m_items.erase(std::next(it).base());
        } else {
            m_items.pop_back();
        }
    }
}

bool ClipboardHistory::onClipboardUpdate() {
    if (m_ignoreNextUpdate) {
        m_ignoreNextUpdate = false;
        return false;
    }

    if (!IsClipboardFormatAvailable(CF_UNICODETEXT)) return false;
    if (!openClipboardWithRetry(m_hwnd)) return false;

    std::wstring captured;
    HANDLE hData = GetClipboardData(CF_UNICODETEXT);
    if (hData) {
        const wchar_t* raw = static_cast<const wchar_t*>(GlobalLock(hData));
        if (raw) {
            size_t len = wcsnlen(raw, kMaxClipChars);
            captured.assign(raw, len);
            GlobalUnlock(hData);
        }
    }
    CloseClipboard();

    std::wstring preview = makePreview(captured);
    if (preview.empty()) return false;

    // Deduplicate: if identical text already exists, preserve pin state and bump to top of its group
    bool wasPinned = false;
    for (auto it = m_items.begin(); it != m_items.end(); ++it) {
        if (it->fullText == captured) {
            wasPinned = it->pinned;
            m_items.erase(it);
            break;
        }
    }

    ClipboardItem item;
    item.id = m_nextId++;
    item.fullText = std::move(captured);
    item.preview = std::move(preview);
    item.timeLabel = currentTimeLabel();
    item.pinned = wasPinned;
    item.charCount = item.fullText.size();

    m_items.insert(m_items.begin(), std::move(item));
    sortPinnedFirst();
    trimToLimit();
    ++m_totalCaptured;
    return true;
}

bool ClipboardHistory::copyItemToClipboard(size_t index) {
    if (index >= m_items.size()) return false;
    const std::wstring text = m_items[index].fullText;
    if (text.empty()) return false;

    if (!openClipboardWithRetry(m_hwnd)) return false;

    const size_t byteSize = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, byteSize);
    if (!hMem) {
        CloseClipboard();
        return false;
    }

    void* dst = GlobalLock(hMem);
    if (!dst) {
        GlobalFree(hMem);
        CloseClipboard();
        return false;
    }
    std::memcpy(dst, text.c_str(), byteSize);
    GlobalUnlock(hMem);

    m_ignoreNextUpdate = true;
    EmptyClipboard();
    if (!SetClipboardData(CF_UNICODETEXT, hMem)) {
        m_ignoreNextUpdate = false;
        GlobalFree(hMem);
        CloseClipboard();
        return false;
    }
    CloseClipboard();

    // Bump copied item to the top of its section (pinned or recent)
    ClipboardItem moved = std::move(m_items[index]);
    moved.timeLabel = currentTimeLabel();
    m_items.erase(m_items.begin() + static_cast<ptrdiff_t>(index));
    m_items.insert(m_items.begin(), std::move(moved));
    sortPinnedFirst();
    return true;
}

void ClipboardHistory::togglePin(size_t index) {
    if (index >= m_items.size()) return;
    m_items[index].pinned = !m_items[index].pinned;
    sortPinnedFirst();
}

void ClipboardHistory::removeItem(size_t index) {
    if (index >= m_items.size()) return;
    m_items.erase(m_items.begin() + static_cast<ptrdiff_t>(index));
}

void ClipboardHistory::clearUnpinned() {
    m_items.erase(
        std::remove_if(m_items.begin(), m_items.end(),
                       [](const ClipboardItem& it) { return !it.pinned; }),
        m_items.end());
}

ClipboardSnapshot ClipboardHistory::getSnapshot() const {
    ClipboardSnapshot snap;
    snap.items = m_items;
    snap.totalCaptured = m_totalCaptured;
    return snap;
}