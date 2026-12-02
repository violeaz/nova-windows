#include "stdafx.h"
#include <initguid.h>
#include "WeaselTSF.h"
#include "CandidateList.h"
#include "ResponseParser.h"

STDMETHODIMP WeaselTSF::DoEditSession(TfEditCookie ec) {
  _inEditSession = true;
  // get commit string from server
  std::wstring commit;
  weasel::Config config;
  auto context = std::make_shared<weasel::Context>();
  weasel::ResponseParser parser(&commit, context.get(), &_status, &config,
                                &_cand->style());

  bool ok = m_client.GetResponseData(std::ref(parser));
  _keyResponsePending = false;

  // Consume the original key response before sending another IPC request;
  // otherwise a permission notification could overwrite a pending commit.
  if (ok)
    _UpdateCloudInputScope(ec);

  _UpdateLanguageBar(_status);

  bool compositionEnded = false;
  if (ok && _status.composing) {
    _pendingUIContext = context;
    _pendingUIStatus = _status;
    _hasPendingUI = true;
  }
  if (ok) {
    _cand->SetCandidateData(*context);
    _inlinePreedit = config.inline_preedit;
    compositionEnded = false;
    if (!commit.empty()) {
      // For auto-selecting, commit and preedit can both exist.
      // Commit the old TSF composition. If Rime immediately has a new
      // preedit (top-word input), _EndComposition() drops the local pointer
      // synchronously, so the following state check starts a new TSF
      // composition instead of observing the old one.
      if (!_IsComposing()) {
        _StartComposition(_pEditSessionContext,
                          _fCUASWorkaroundEnabled && !config.inline_preedit);
      }
      _InsertText(_pEditSessionContext, commit);
      // Keep the candidate UI alive while the replacement composition is
      // being created; otherwise the key-down path destroys the old window
      // and the new one cannot be positioned until key-up.
      _EndComposition(_pEditSessionContext, false, !_status.composing);
      compositionEnded = true;
      _committed = TRUE;
    } else {
      _committed = FALSE;
    }
    if (_status.composing && (compositionEnded || !_IsComposing())) {
      _StartComposition(_pEditSessionContext,
                        _fCUASWorkaroundEnabled && !config.inline_preedit);
    } else if (!_status.composing && _IsComposing()) {
      _EndComposition(_pEditSessionContext, true);
    }
    if (_IsComposing() && config.inline_preedit) {
      _ShowInlinePreedit(_pEditSessionContext, context);
    }
  }

  // For a normal update, position the panel before publishing new candidates.
  // After a commit, the replacement composition's extent session flushes the
  // pending UI from _SetCompositionPosition().
  if (ok && _IsComposing() && !compositionEnded)
    _UpdateCompositionWindow(_pEditSessionContext);

  // Wait for the current composition's real text extent before painting new
  // candidates. This avoids one frame at the previous caret position.
  if (!(_status.composing && _IsComposing())) {
    _UpdateUI(*context, _status);
  }

  _inEditSession = false;
  if (_cloudRefreshPending && _cloudNotifyWindow)
    PostMessageW(_cloudNotifyWindow, WM_NOVA_CLOUD_RESULT, 0, 0);
  return TRUE;
}

void WeaselTSF::_ResetCloudInputScope() {
  _cloudRefreshPending = false;
  _cloudContext.Release();
  _cloudWindow = nullptr;
  _cloudScope = nova::CloudInputScope::Pending;
}

void WeaselTSF::_UpdateCloudInputScope(TfEditCookie cookie) {
  if (!_cloudContext || _cloudContext != _pEditSessionContext ||
      _cloudWindow != GetFocus())
    return;
  com_ptr<ITfDocumentMgr> document;
  com_ptr<ITfContext> focused;
  if (FAILED(_pThreadMgr->GetFocus(&document)) || !document ||
      FAILED(document->GetTop(&focused)) || focused != _cloudContext)
    return;  // A delayed edit session must not enable another field.
  DWORD cloud = 0, size = sizeof(cloud);
  if (RegGetValueW(HKEY_CURRENT_USER, WEASEL_REG_KEY, L"NovaCloudPinyin",
                  RRF_RT_REG_DWORD, nullptr, &cloud, &size) != ERROR_SUCCESS || !cloud)
    return;
  const auto scope = nova::IsPasswordEdit(GetFocus())
                         ? nova::CloudInputScope::Private
                         : nova::ReadCloudInputScope(_cloudContext.p, cookie);
  if (scope != _cloudScope) {
    // The server refreshes the existing composition immediately, so the last
    // typed syllable can query the cloud without waiting for another key.
    if (m_client.NovaAction(weasel::NOVA_ACT_CLOUD_SCOPE, static_cast<int>(scope)))
      _cloudScope = scope;
  }
}
