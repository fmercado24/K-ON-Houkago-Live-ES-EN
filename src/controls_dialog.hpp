#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "native_button_map.hpp"
#include "native_controls_file.hpp"
#include "ui_text.hpp"
#include <windows.h>
#include <commctrl.h>
#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

// Modal Win32 dialog to view and edit config/controls.ini for keyboard and
// Xbox / PlayStation / Nintendo / generic controllers.
namespace kon {
namespace controls_dialog_detail {
constexpr int kDeviceCombo = 2001;
constexpr int kActionBase = 2100; // 2100..2107
constexpr int kResetButton = 2201;
constexpr int kSaveButton = 2202;
constexpr int kCancelButton = 2203;

// The table of bindings and the file format are shared with the in-game menu.
using namespace controls_file;

inline std::wstring utf8_to_wide(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring w(n > 0 ? std::size_t(n) : 0u, L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
    return w;
}

inline std::string wide_to_utf8(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(n > 0 ? std::size_t(n) : 0u, '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}
} // namespace controls_dialog_detail

class ControlsDialog {
public:
    ControlsDialog(HWND owner, std::filesystem::path file)
        : owner_(owner), file_(std::move(file)) {
        if (HDC dc = GetDC(owner_)) {
            dpi_ = GetDeviceCaps(dc, LOGPIXELSX);
            ReleaseDC(owner_, dc);
        }
        if (dpi_ < 96) dpi_ = 96;
        state_.load(file_);
    }

    ~ControlsDialog() {
        if (font_) DeleteObject(font_);
        if (bold_) DeleteObject(bold_);
        if (small_) DeleteObject(small_);
        if (bg_brush_) DeleteObject(bg_brush_);
    }

    bool run() {
        WNDCLASSEXW wc{sizeof wc};
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = &ControlsDialog::window_proc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        wc.hIcon = LoadIconW(wc.hInstance, MAKEINTRESOURCEW(1));
        wc.hbrBackground = nullptr;
        wc.lpszClassName = L"KOnControlsDialog";
        RegisterClassExW(&wc);

        RECT rc{0, 0, sc(470), sc(338)};
        const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN;
        AdjustWindowRectEx(&rc, style, FALSE, WS_EX_CONTROLPARENT);
        const int w = rc.right - rc.left, h = rc.bottom - rc.top;
        int x = (GetSystemMetrics(SM_CXSCREEN) - w) / 2;
        int y = (GetSystemMetrics(SM_CYSCREEN) - h) / 2;
        if (owner_ && IsWindow(owner_)) {
            RECT orc{};
            GetWindowRect(owner_, &orc);
            x = orc.left + ((orc.right - orc.left) - w) / 2;
            y = orc.top + ((orc.bottom - orc.top) - h) / 2;
        }

        if (owner_) EnableWindow(owner_, FALSE);
        hwnd_ = CreateWindowExW(WS_EX_CONTROLPARENT, L"KOnControlsDialog",
            kon::tr(L"Controles - K-On! Houkago Live!! Recompiled", L"Controls - K-On! Houkago Live!! Recompiled"),
            style, x, y, w, h, owner_, nullptr, wc.hInstance, this);
        if (!hwnd_) {
            if (owner_) EnableWindow(owner_, TRUE);
            return false;
        }
        ShowWindow(hwnd_, SW_SHOWNORMAL);
        UpdateWindow(hwnd_);

        MSG msg{};
        BOOL gm = 0;
        while (!done_) {
            gm = GetMessageW(&msg, nullptr, 0, 0);
            if (gm <= 0) break;
            if (!hwnd_ || !IsDialogMessageW(hwnd_, &msg)) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        }
        const bool got_quit = !done_ && gm == 0;
        if (hwnd_ && IsWindow(hwnd_)) DestroyWindow(hwnd_);
        if (got_quit) PostQuitMessage(int(msg.wParam));
        if (owner_ && IsWindow(owner_)) {
            EnableWindow(owner_, TRUE);
            SetForegroundWindow(owner_);
        }
        return saved_;
    }

private:
    int sc(int v) const { return MulDiv(v, dpi_, 96); }
    HFONT make_font(int pt, int weight) const {
        return CreateFontW(-MulDiv(pt, dpi_, 72), 0, 0, 0, weight, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
            DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    }

    void read_current_device_ui() {
        for (std::size_t a = 0; a < 8; ++a) {
            if (!combos_[a]) continue;
            const int sel = int(SendMessageW(combos_[a], CB_GETCURSEL, 0, 0));
            if (sel < 0) continue;
            wchar_t buf[64]{};
            SendMessageW(combos_[a], CB_GETLBTEXT, WPARAM(sel), reinterpret_cast<LPARAM>(buf));
            state_.bindings[device_][a] = controls_dialog_detail::wide_to_utf8(buf);
        }
    }

    void populate_device_ui(std::size_t dev) {
        device_ = dev;
        const auto opts = controls_dialog_detail::options_for_device(dev);
        for (std::size_t a = 0; a < 8; ++a) {
            HWND cb = combos_[a];
            SendMessageW(cb, CB_RESETCONTENT, 0, 0);
            int match = 0;
            for (std::size_t i = 0; i < opts.size(); ++i) {
                const auto wopt = controls_dialog_detail::utf8_to_wide(opts[i]);
                SendMessageW(cb, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(wopt.c_str()));
                if (opts[i] == state_.bindings[dev][a]) match = int(i);
            }
            SendMessageW(cb, CB_SETCURSEL, WPARAM(match), 0);
        }
    }

    bool create_controls() {
        font_ = make_font(10, FW_NORMAL);
        bold_ = make_font(10, FW_SEMIBOLD);
        small_ = make_font(9, FW_NORMAL);
        bg_brush_ = CreateSolidBrush(RGB(255, 247, 250));
        const auto inst = GetModuleHandleW(nullptr);
        const int m = sc(18);
        int y = sc(14);

        HWND title = CreateWindowExW(0, L"STATIC",
            kon::tr(L"Configuración de botones (config/controls.ini)", L"Button configuration (config/controls.ini)"),
            WS_CHILD | WS_VISIBLE | SS_LEFT, m, y, sc(434), sc(22), hwnd_, nullptr, inst, nullptr);
        SendMessageW(title, WM_SETFONT, reinterpret_cast<WPARAM>(bold_), TRUE);
        y += sc(28);

        HWND dev_lbl = CreateWindowExW(0, L"STATIC", kon::tr(L"Dispositivo:", L"Device:"),
            WS_CHILD | WS_VISIBLE | SS_LEFT, m, y + sc(4), sc(105), sc(20), hwnd_, nullptr, inst, nullptr);
        SendMessageW(dev_lbl, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);

        device_combo_ = CreateWindowExW(0, L"COMBOBOX", nullptr,
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
            m + sc(110), y, sc(324), sc(200), hwnd_,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(controls_dialog_detail::kDeviceCombo)), inst, nullptr);
        SendMessageW(device_combo_, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
        for (std::size_t d = 0; d < controls_dialog_detail::kDevices.size(); ++d) {
            SendMessageW(device_combo_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(controls_dialog_detail::device_label(d)));
        }
        SendMessageW(device_combo_, CB_SETCURSEL, 0, 0);
        y += sc(38);

        for (std::size_t a = 0; a < 8; ++a) {
            const int col = int(a / 4);
            const int row = int(a % 4);
            const int x = m + col * sc(222);
            const int ry = y + row * sc(34);
            HWND lbl = CreateWindowExW(0, L"STATIC", controls_dialog_detail::action_label(a),
                WS_CHILD | WS_VISIBLE | SS_LEFT, x, ry + sc(4), sc(104), sc(20), hwnd_, nullptr, inst, nullptr);
            SendMessageW(lbl, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);

            combos_[a] = CreateWindowExW(0, L"COMBOBOX", nullptr,
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
                x + sc(106), ry, sc(104), sc(260), hwnd_,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(controls_dialog_detail::kActionBase + int(a))),
                inst, nullptr);
            SendMessageW(combos_[a], WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
        }
        y += sc(4 * 34 + 10);

        note_ = CreateWindowExW(0, L"STATIC",
            kon::tr(L"Teclado fijo: Flechas = cruceta · I/J/K/L = stick analógico · F1 = ayuda · F3 = FPS · F8 = online · F11 = pantalla completa.",
                    L"Fixed keyboard: Arrows = D-pad · I/J/K/L = analog stick · F1 = help · F3 = FPS · F8 = online · F11 = fullscreen."),
            WS_CHILD | WS_VISIBLE | SS_LEFT, m, y, sc(434), sc(36), hwnd_, nullptr, inst, nullptr);
        SendMessageW(note_, WM_SETFONT, reinterpret_cast<WPARAM>(small_), TRUE);
        y += sc(48);

        HWND reset_btn = CreateWindowExW(0, L"BUTTON", kon::tr(L"Restaurar dispositivo", L"Reset device"),
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
            m, y, sc(166), sc(32), hwnd_,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(controls_dialog_detail::kResetButton)), inst, nullptr);
        HWND save_btn = CreateWindowExW(0, L"BUTTON", kon::tr(L"Guardar", L"Save"),
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
            sc(470) - m - sc(200), y, sc(96), sc(32), hwnd_,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(controls_dialog_detail::kSaveButton)), inst, nullptr);
        HWND cancel_btn = CreateWindowExW(0, L"BUTTON", kon::tr(L"Cancelar", L"Cancel"),
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
            sc(470) - m - sc(96), y, sc(96), sc(32), hwnd_,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(controls_dialog_detail::kCancelButton)), inst, nullptr);
        for (HWND b : {reset_btn, save_btn, cancel_btn})
            SendMessageW(b, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);

        populate_device_ui(0);
        return true;
    }

    static LRESULT CALLBACK window_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        auto* self = reinterpret_cast<ControlsDialog*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        switch (msg) {
        case WM_NCCREATE: {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
            self = static_cast<ControlsDialog*>(cs->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
            if (self) self->hwnd_ = hwnd;
            return TRUE;
        }
        case WM_CREATE:
            return (self && self->create_controls()) ? 0 : -1;
        case WM_ERASEBKGND:
            if (self && self->bg_brush_) {
                RECT rc{};
                GetClientRect(hwnd, &rc);
                FillRect(reinterpret_cast<HDC>(wp), &rc, self->bg_brush_);
                return 1;
            }
            break;
        case WM_CTLCOLORSTATIC:
            if (self && self->bg_brush_) {
                HDC dc = reinterpret_cast<HDC>(wp);
                SetBkMode(dc, TRANSPARENT);
                if (reinterpret_cast<HWND>(lp) == self->note_) SetTextColor(dc, RGB(102, 102, 102));
                else SetTextColor(dc, RGB(43, 43, 43));
                return reinterpret_cast<LRESULT>(self->bg_brush_);
            }
            break;
        case WM_COMMAND:
            if (!self) break;
            if (LOWORD(wp) == controls_dialog_detail::kDeviceCombo && HIWORD(wp) == CBN_SELCHANGE) {
                self->read_current_device_ui();
                const int sel = int(SendMessageW(self->device_combo_, CB_GETCURSEL, 0, 0));
                if (sel >= 0 && sel < 5) self->populate_device_ui(std::size_t(sel));
                return 0;
            }
            if (LOWORD(wp) == controls_dialog_detail::kResetButton) {
                self->state_.reset_device(self->device_);
                self->populate_device_ui(self->device_);
                return 0;
            }
            if (LOWORD(wp) == controls_dialog_detail::kSaveButton || LOWORD(wp) == IDOK) {
                self->read_current_device_ui();
                if (!self->state_.save(self->file_)) {
                    MessageBoxW(hwnd, kon::tr(L"No se pudo guardar config/controls.ini.", L"Could not save config/controls.ini."),
                        kon::tr(L"Controles", L"Controls"), MB_OK | MB_ICONERROR);
                    return 0;
                }
                self->saved_ = true;
                DestroyWindow(hwnd);
                return 0;
            }
            if (LOWORD(wp) == controls_dialog_detail::kCancelButton || LOWORD(wp) == IDCANCEL) {
                DestroyWindow(hwnd);
                return 0;
            }
            break;
        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            if (self) self->done_ = true;
            return 0;
        case WM_NCDESTROY:
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            if (self) self->hwnd_ = nullptr;
            break;
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    }

    HWND owner_ = nullptr, hwnd_ = nullptr, device_combo_ = nullptr, note_ = nullptr;
    std::array<HWND, 8> combos_{};
    std::filesystem::path file_;
    controls_dialog_detail::ControlsState state_;
    std::size_t device_ = 0;
    int dpi_ = 96;
    bool done_ = false, saved_ = false;
    HFONT font_ = nullptr, bold_ = nullptr, small_ = nullptr;
    HBRUSH bg_brush_ = nullptr;
};

inline bool run_controls_dialog(HWND owner, const std::filesystem::path& file) {
    ControlsDialog dialog(owner, file);
    return dialog.run();
}
} // namespace kon
