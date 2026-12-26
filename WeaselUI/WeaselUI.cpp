#include "WeaselPanel.h"
#include "NovaCompatPanel.h"
#include <WeaselUI.h>

namespace weasel {
// ----------------------------------------------------------------------------
class UIImpl {
 public:
  std::unique_ptr<WeaselPanel> native;
  std::unique_ptr<NovaCompatPanel> software;
  UIImpl(UI& ui, bool compat) {
    if (compat) software = std::make_unique<NovaCompatPanel>(ui);
    else native = std::make_unique<WeaselPanel>(ui);
  }
  template<class F> auto WithPanel(F fn) const -> decltype(fn(*native)) {
    if (software) return fn(*software);
    return fn(*native);
  }
  ~UIImpl() {}
  bool IsShown() const {
    return WithPanel([](auto& p) { return p.IsWindow() && ::IsWindowVisible(p.hwnd()); });
  }
  void Refresh() {
    if (!WithPanel([&](auto& p) { return p.IsWindow(); }))
      return;
    WithPanel([&](auto& p) { return p.Refresh(); });
  }
  void RepositionPreview() {
    if (WithPanel([&](auto& p) { return p.IsWindow(); }))
      WithPanel([&](auto& p) { return p.RepositionPreview(); });
  }
  void Show() {
    if (!WithPanel([&](auto& p) { return p.IsWindow(); }))
      return;
    WithPanel([&](auto& p) { return p.ShowWindow(SW_SHOWNA); });
  }
  void Hide() {
    if (!WithPanel([&](auto& p) { return p.IsWindow(); }))
      return;
    WithPanel([&](auto& p) { return p.ShowWindow(SW_HIDE); });
  }
  void ShowWithTimeout(size_t millisec) { WithPanel([&](auto& p) { return p.ShowWithTimeout(millisec); }); }
  bool IsCountingDown() const { return WithPanel([&](auto& p) { return p.IsCountingDown(); }); }
  void PostServerSnapshot(ServerUiSnapshot snapshot) {
    if (native)
      native->PostServerSnapshot(std::move(snapshot));
  }
};
// ----------------------------------------------------------------------------
BOOL UI::IsCountingDown() const {
  return pimpl_ && pimpl_->WithPanel([&](auto& p) { return p.IsCountingDown(); });
};

UI::UI() : pimpl_(nullptr), in_server_(false) {}

UI::~UI() {
  if (pimpl_)
    Destroy(true);
}
BOOL UI::IsShown() const {
  return pimpl_ && pimpl_->IsShown();
}
void UI::UpdateInputPosition(RECT const& rc) {
  input_pos_ = rc;
  has_input_pos_ = true;
  if (pimpl_) {
    pimpl_->WithPanel([&](auto& p) { return p.MoveTo(rc); });
  }
}
void UI::Update(const Context& ctx, const Status& status) {
  if (ctx_ == ctx && status_ == status)
    return;
  ctx_ = ctx;
  status_ = status;
  if (style_.candidate_abbreviate_length > 0) {
    for (auto& c : ctx_.cinfo.candies) {
      if (c.str.length() > (size_t)style_.candidate_abbreviate_length) {
        c.str =
            c.str.substr(0, (size_t)style_.candidate_abbreviate_length - 1) +
            L"..." + c.str.substr(c.str.length() - 1);
      }
    }
  }
  Refresh();
}
void UI::PostServerSnapshot(ServerUiSnapshot snapshot) {
  if (pimpl_) {
    pimpl_->PostServerSnapshot(std::move(snapshot));
  }
}
void UI::Refresh() {
  if (pimpl_) {
    pimpl_->Refresh();
  }
}
void UI::RepositionPreview() {
  if (pimpl_)
    pimpl_->RepositionPreview();
}
void UI::ShowWithTimeout(size_t millisec) {
  if (pimpl_) {
    pimpl_->ShowWithTimeout(millisec);
  }
}
void UI::Show() {
  if (pimpl_) {
    pimpl_->Show();
  }
}
void UI::Hide() {
  if (pimpl_) {
    pimpl_->Hide();
  }
}
void UI::Destroy(bool full) {
  has_input_pos_ = false;
  if (pimpl_) {
    if (pimpl_->WithPanel([&](auto& p) { return p.IsWindow(); }))
      pimpl_->WithPanel([&](auto& p) { return p.DestroyWindow(); });
    if (full) {
      // ensure window resources and shared devices are released
      pimpl_->WithPanel([&](auto& p) { return p.ReleaseAllResources(); });
      pimpl_.reset();
    }
  }
}
bool UI::Create(HWND parent, bool preview_mode) {
  if (pimpl_) {
    pimpl_->WithPanel([&](auto& p) { return p.SetPreviewMode(preview_mode); });
  } else {
    pimpl_ = std::make_unique<UIImpl>(
        *this, !in_server_ && !preview_mode && UseNovaCompatPanel());
    if (!pimpl_)
      return false;
  }
  const bool ok = pimpl_->WithPanel(
      [&](auto& p) { return !!p.Create(parent, preview_mode); });
  if (ok && has_input_pos_ && !preview_mode) {
    pimpl_->WithPanel([&](auto& p) { return p.MoveTo(input_pos_); });
  }
  return ok;
}
bool UI::GetIsReposition() {
  return pimpl_ && pimpl_->WithPanel([&](auto& p) { return p.GetIsReposition(); });
}

HWND UI::hwnd() {
  if (pimpl_ && pimpl_->WithPanel([&](auto& p) { return p.IsWindow(); }))
    return pimpl_->WithPanel([&](auto& p) { return p.hwnd(); });
  return nullptr;
}
}  // namespace weasel
