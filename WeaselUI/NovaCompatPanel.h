#pragma once
// Layered, software-rendered candidate window for graphics-hook hosts.
// No D3D device, DXGI swap chain or DirectComposition objects enter the game.
#include "NovaRenderer.h"
#include <NovaTheme.h>
#include <NovaDpiCompat.h>
#include <NovaDiagLog.h>
#include <WeaselIPC.h>
#include <wincodec.h>
#include <windowsx.h>
#include <algorithm>
#include <cmath>

namespace weasel {
inline bool UseNovaCompatPanel() {
  wchar_t path[MAX_PATH]{};
  GetModuleFileNameW(nullptr, path, MAX_PATH);
  const wchar_t* base = wcsrchr(path, L'\\');
  base = base ? base + 1 : path;
  for (const auto name : {L"NRC-Win64-Shipping.exe", L"CasualtiesUnknown.exe",
                          L"steamwebhelper.exe", L"gameoverlayui.exe", L"gameoverlayui64.exe"})
    if (!_wcsicmp(base, name)) return true;
  return GetModuleHandleW(L"GameOverlayRenderer64.dll") ||
         GetModuleHandleW(L"GameOverlayRenderer.dll");
}

class NovaCompatPanel {
 public:
  explicit NovaCompatPanel(UI& ui) : ui_(ui) {}
  ~NovaCompatPanel() { DestroyWindow(); }
  bool IsWindow() const { return ::IsWindow(hwnd_); }
  HWND hwnd() const { return hwnd_; }
  bool GetIsReposition() const { return false; }
  bool IsCountingDown() const { return false; }
  void SetPreviewMode(bool) {}
  void RepositionPreview() {}
  void ShowWithTimeout(size_t) { ShowWindow(SW_SHOWNOACTIVATE); }
  void ShowWindow(int command) {
    if (command != SW_HIDE) Refresh();
    if (hwnd_) ::ShowWindow(hwnd_, command == SW_HIDE || !painted_ ? SW_HIDE : SW_SHOWNOACTIVATE);
  }
  void DestroyWindow() {
    if (hwnd_) ::DestroyWindow(hwnd_);
    hwnd_ = nullptr;
    painted_ = false;
  }
  void ReleaseAllResources() {
    DestroyWindow(); renderer_.Reset(); target_.Reset(); bitmap_.Reset();
    dwrite_.Reset(); d2d_.Reset(); wic_.Reset();
  }
  bool Create(HWND parent, bool = false) {
    if (IsWindow()) return true;
    parent_ = parent;
    HMODULE module = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                      reinterpret_cast<LPCWSTR>(&WindowProc), &module);
    WNDCLASSW cls{}; cls.hInstance = module; cls.lpfnWndProc = WindowProc;
    cls.lpszClassName = L"NovaSoftwareCandidateWindow"; cls.hCursor = LoadCursor(nullptr, IDC_ARROW);
    RegisterClassW(&cls);
    hwnd_ = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE,
                          cls.lpszClassName, L"Nova", WS_POPUP, 0, 0, 1, 1,
                          nullptr, nullptr, module, this);
    nova_diag::LogIfChanged("panel.software", hwnd_ ? "created (no D3D)" : "window creation failed");
    return hwnd_ != nullptr;
  }
  void MoveTo(RECT rect) { caret_ = rect; }
  void Refresh() {
    if (!hwnd_) return;
    painted_ = false;
    if (!d2d_ && FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2d_.GetAddressOf()))) return;
    if (!dwrite_ && FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                             reinterpret_cast<IUnknown**>(dwrite_.GetAddressOf())))) return;
    if (!wic_ && FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                        IID_PPV_ARGS(wic_.GetAddressOf())))) return;
    RECT anchor = caret_;
    if (anchor.bottom <= anchor.top) {
      RECT window{};
      if (!GetWindowRect(parent_, &window)) SystemParametersInfoW(SPI_GETWORKAREA, 0, &window, 0);
      anchor = {window.left + 32, window.bottom - 160, window.left + 33, window.bottom - 140};
    }
    MONITORINFO mi{sizeof(mi)};
    HMONITOR monitor = MonitorFromRect(&anchor, MONITOR_DEFAULTTONEAREST);
    GetMonitorInfoW(monitor, &mi);
    const RECT work = mi.rcWork;
    UINT dx = 96, dy = 96;
    nova_win::GetDpiForMonitorCompat(monitor, MDT_EFFECTIVE_DPI, &dx, &dy);
    scale_ = static_cast<float>(dy) / 96.0f;
    if (scale_ <= 0) scale_ = 1;
    NovaRenderer::Style style;
    style.face = ui_.style().font_face;
    style.font_size = (ui_.style().font_point > 0 ? ui_.style().font_point : 15) * 96.0 / 72.0;
    style.linear = ui_.style().layout_type == UIStyle::LAYOUT_HORIZONTAL;
    style.inline_preedit = ui_.style().inline_preedit;
    style.theme = nova_theme::current();
    const bool upward = work.bottom - anchor.bottom < NovaRenderer::FullHeight(style) * scale_;
    if (!renderer_.Build(dwrite_.Get(), ui_.ctx(), style, (work.right - work.left - 16) / scale_, upward)) {
      ::ShowWindow(hwnd_, SW_HIDE); return;
    }
    int width = static_cast<int>(std::ceil(renderer_.width() * scale_));
    int height = static_cast<int>(std::ceil(renderer_.height() * scale_));
    if (width < 1 || height < 1 || width > 8192 || height > 4096) return;
    target_.Reset(); bitmap_.Reset();
    if (FAILED(wic_->CreateBitmap(width, height, GUID_WICPixelFormat32bppPBGRA,
                                  WICBitmapCacheOnLoad, bitmap_.GetAddressOf()))) return;
    auto props = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
    if (FAILED(d2d_->CreateWicBitmapRenderTarget(bitmap_.Get(), props, target_.GetAddressOf()))) return;
    target_->BeginDraw(); target_->Clear(D2D1::ColorF(0, 0.f));
    renderer_.Paint(target_.Get(), scale_, -1);
    if (FAILED(target_->EndDraw())) return;
    BITMAPINFO info{}; info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = width; info.bmiHeader.biHeight = -height;
    info.bmiHeader.biPlanes = 1; info.bmiHeader.biBitCount = 32;
    HDC dc = CreateCompatibleDC(nullptr); void* pixels = nullptr;
    HBITMAP dib = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
    if (!dc || !dib) { if (dib) DeleteObject(dib); if (dc) DeleteDC(dc); return; }
    HGDIOBJ old = SelectObject(dc, dib);
    if (SUCCEEDED(bitmap_->CopyPixels(nullptr, width * 4, width * height * 4, static_cast<BYTE*>(pixels)))) {
      POINT pos{(std::max)(work.left, (std::min)(anchor.left, work.right - width)),
                upward ? anchor.top - height - 2 : anchor.bottom};
      pos.y = (std::max)(work.top, (std::min)(pos.y, work.bottom - height));
      POINT from{}; SIZE size{width, height}; BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
      painted_ = !!UpdateLayeredWindow(hwnd_, nullptr, &pos, &size, dc, &from, 0, &blend, ULW_ALPHA);
      SetWindowPos(hwnd_, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
    SelectObject(dc, old); DeleteObject(dib); DeleteDC(dc);
  }
 private:
  static LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto self = reinterpret_cast<NovaCompatPanel*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
      self = static_cast<NovaCompatPanel*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
      SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    if (self && msg == WM_LBUTTONUP && self->ui_.novaCallback()) {
      NovaUIHit hit{};
      int index = self->renderer_.HitTest(GET_X_LPARAM(lp) / self->scale_, GET_Y_LPARAM(lp) / self->scale_);
      if (self->renderer_.GetHit(index, &hit)) {
        int kind = -1, value = hit.value;
        switch (hit.action) {
          case NOVA_ACTION_SELECT: kind = NOVA_ACT_SELECT; break;
          case NOVA_ACTION_PIN: kind = NOVA_ACT_PIN; break;
          case NOVA_ACTION_FOCUS: kind = NOVA_ACT_CURSOR; value = self->renderer_.BlockEnd(hit.value); break;
          case NOVA_ACTION_LETTER: kind = NOVA_ACT_LETTER; break;
          case NOVA_ACTION_CURSOR: kind = NOVA_ACT_CURSOR; break;
          default: break;
        }
        if (kind >= 0 && value >= 0) self->ui_.novaCallback()(kind, value);
      }
      return 0;
    }
    if (self && msg == WM_MOUSEWHEEL && self->ui_.novaCallback()) {
      self->ui_.novaCallback()(NOVA_ACT_PAGE, GET_WHEEL_DELTA_WPARAM(wp) > 0 ? 1 : 0); return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
  }
  UI& ui_; HWND hwnd_ = nullptr, parent_ = nullptr; RECT caret_{};
  bool painted_ = false; float scale_ = 1; NovaRenderer renderer_;
  Microsoft::WRL::ComPtr<ID2D1Factory> d2d_;
  Microsoft::WRL::ComPtr<IDWriteFactory> dwrite_;
  Microsoft::WRL::ComPtr<IWICImagingFactory> wic_;
  Microsoft::WRL::ComPtr<IWICBitmap> bitmap_;
  Microsoft::WRL::ComPtr<ID2D1RenderTarget> target_;
};
} // namespace weasel
