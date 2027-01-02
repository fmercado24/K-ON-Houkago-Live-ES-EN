#pragma once
#include "kon_version.h"
#include "native_menu_model.hpp"
#include "native_game_menu.hpp"
#include "native_port_settings.hpp"
#include "native_stats.hpp"
#include "native_video_settings.hpp"
#include "ui_text.hpp"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <functional>
#include <string>
#include <vector>
// In-game menu of the Windows version, opened with F1 or START + SELECT and
// drawn over the picture with GDI. It belongs to the presentation thread:
// keys, mouse and controller arrive there, also while the game is stopped.
namespace kon {
class WindowsGameMenu : public GameMenuModel {
public:
    // `x`,`y` in the coordinates of the last drawing.
    void pointer(int x, int y, bool click, std::uint64_t now_ms) {
        for (std::size_t i = 0; i < hit_.size(); ++i) {
            const POINT p{x, y};
            if (!PtInRect(&hit_[i], p)) continue;
            if (row_ != int(i)) { row_ = int(i); changed(); }
            if (click) { activate(row_, x < (hit_[i].left + hit_[i].right) * 2 / 3 && has_value(row_) ? -1 : 1, now_ms); changed(); }
            return;
        }
    }
    RECT layout(int width, int height) const {
        if (page_ == Page::Countdown) { // a small box: the player must see the notes
            const int side = height / 4;
            return {(width - side) / 2, (height - side) / 2, (width + side) / 2, (height + side) / 2};
        }
        const int w = std::min(width - 8, std::max(int(width * 0.62), std::min(width - 8, 300)));
        const int h = std::min(height - 8, int(height * 0.86));
        return {(width - w) / 2, (height - h) / 2, (width - w) / 2 + w, (height - h) / 2 + h};
    }
    void draw(HDC dc, int width, int height) {
        const RECT box = layout(width, height);
        const int saved = SaveDC(dc);
        SetBkMode(dc, TRANSPARENT);
        const HBRUSH panel = CreateSolidBrush(RGB(26, 21, 38)), edge = CreateSolidBrush(RGB(120, 100, 150)), pick = CreateSolidBrush(RGB(136, 14, 79));
        FillRect(dc, &box, panel); FrameRect(dc, &box, edge);
        const int box_height = int(box.bottom - box.top), box_width = int(box.right - box.left);
        const int guess = std::max(11, box_height / 19); // characters per line of the message at the usual size
        const int px = std::max(10, text_size(box_height, message_lines((box_width - 2 * guess) * 5 / std::max(1, guess * 2)))), pad = px;
        const HFONT normal = font(px, FW_NORMAL), bold = font(px, FW_SEMIBOLD), small = font(std::max(10, px * 4 / 5), FW_NORMAL), big = font(std::max(12, int(box.bottom - box.top) * 3 / 4), FW_BOLD);
        hit_.clear();
        if (page_ == Page::Countdown) {
            SelectObject(dc, big); SetTextColor(dc, RGB(255, 255, 255));
            RECT r = box; DrawTextW(dc, std::to_wstring(std::max(1u, shown_second_)).c_str(), -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        } else {
            RECT head{box.left + pad, box.top + pad * 2 / 3, box.right - pad, box.top + pad * 2 / 3 + px * 3 / 2};
            SelectObject(dc, bold); SetTextColor(dc, RGB(255, 196, 225));
            DrawTextW(dc, title(), -1, &head, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            SelectObject(dc, small); SetTextColor(dc, RGB(175, 165, 195));
            if (page_ == Page::Main) DrawTextW(dc, L"v" KON_VERSION_WIDE, -1, &head, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
            int y = head.bottom + px / 2;
            const auto note = message();
            if (!note.empty()) {
                SelectObject(dc, small); SetTextColor(dc, RGB(225, 220, 235));
                RECT r{box.left + pad, y, box.right - pad, box.bottom};
                RECT calc = r; DrawTextW(dc, note.c_str(), -1, &calc, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
                DrawTextW(dc, note.c_str(), -1, &r, DT_WORDBREAK | DT_NOPREFIX);
                y = calc.bottom + px / 2;
            }
            const auto list = rows();
            const int step = std::min(px * 3 / 2, std::max(1, int(box.bottom - y - px * 2) / std::max(1, int(list.size()))));
            for (std::size_t i = 0; i < list.size(); ++i, y += step) {
                const RECT r{box.left + pad / 2, y, box.right - pad / 2, y + step};
                hit_.push_back(r);
                if (int(i) == row_) FillRect(dc, &r, pick);
                RECT t{r.left + pad / 2, r.top, r.right - pad / 2, r.bottom};
                SelectObject(dc, int(i) == row_ ? bold : normal); SetTextColor(dc, RGB(255, 255, 255));
                DrawTextW(dc, list[i].label.c_str(), -1, &t, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
                if (!list[i].value.empty()) DrawTextW(dc, (L"‹  " + list[i].value + L"  ›").c_str(), -1, &t, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            }
            SelectObject(dc, small); SetTextColor(dc, RGB(175, 165, 195));
            RECT foot{box.left + pad, box.bottom - px * 3 / 2, box.right - pad, box.bottom - px / 3};
            DrawTextW(dc, tr(L"↑↓ elegir   ←→ cambiar   Intro/A aceptar   Esc/B volver", L"↑↓ select   ←→ change   Enter/A accept   Esc/B back"), -1, &foot, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        }
        RestoreDC(dc, saved);
        for (const HFONT f : {normal, bold, small, big}) DeleteObject(f);
        for (const HBRUSH b : {panel, edge, pick}) DeleteObject(b);
    }
private:
    std::vector<RECT> hit_;
    static HFONT font(int px, int weight) {
        return CreateFontW(-px, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    }
};
} // namespace kon
