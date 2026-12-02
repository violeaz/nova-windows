#pragma once

#include <windows.h>
#include <msctf.h>
#include <inputscope.h>
#include <atlcomcli.h>

namespace nova {

// Values also used by the IPC scope notification and settings diagnostics.
enum class CloudInputScope : int {
  Pending = 5,
  Private = 6,
  Unavailable = 7,
  Allowed = 8,
};

inline bool IsPasswordEdit(HWND window) {
  wchar_t name[32] = {};
  return window && GetClassNameW(window, name, _countof(name)) &&
         (_wcsicmp(name, L"Edit") == 0 || _wcsnicmp(name, L"RichEdit", 8) == 0) &&
         (GetWindowLongPtrW(window, GWL_STYLE) & ES_PASSWORD);
}

// Run inside the host's granted edit session. Requesting a separate synchronous
// session from OnTestKeyDown/Up can fail even in an ordinary text field.
template <class Context>
CloudInputScope ReadCloudInputScope(Context* context, TfEditCookie cookie) {
  if (!context)
    return CloudInputScope::Unavailable;
  CComPtr<ITfReadOnlyProperty> property;
  const HRESULT hr = context->GetAppProperty(GUID_PROP_INPUTSCOPE, &property);
  if (hr == S_FALSE || hr == E_NOTIMPL)
    return CloudInputScope::Allowed;
  if (FAILED(hr) || !property)
    return CloudInputScope::Unavailable;

  // The input scope belongs to the current selection, not the document start.
  TF_SELECTION selection = {};
  ULONG fetched = 0;
  const HRESULT selection_hr = context->GetSelection(
      cookie, TF_DEFAULT_SELECTION, 1, &selection, &fetched);
  CComPtr<ITfRange> range;
  range.Attach(selection.range);
  if (FAILED(selection_hr) || !fetched || !range)
    return CloudInputScope::Unavailable;
  CComVariant value;
  if (FAILED(property->GetValue(cookie, range, &value)))
    return CloudInputScope::Unavailable;
  if (value.vt == VT_EMPTY)
    return CloudInputScope::Allowed;
  CComPtr<ITfInputScope> input_scope;
  if (value.vt != VT_UNKNOWN || !value.punkVal ||
      FAILED(value.punkVal->QueryInterface(&input_scope)))
    return CloudInputScope::Unavailable;
  InputScope* scopes = nullptr;
  UINT count = 0;
  if (FAILED(input_scope->GetInputScopes(&scopes, &count)))
    return CloudInputScope::Unavailable;
  auto result = CloudInputScope::Allowed;
  if (count && !scopes)
    return CloudInputScope::Unavailable;
  for (UINT i = 0; i < count; ++i) {
    switch (scopes[i]) {
      case IS_PASSWORD:
      case IS_NUMERIC_PASSWORD:
      case IS_NUMERIC_PIN:
      case IS_ALPHANUMERIC_PIN:
      case IS_ALPHANUMERIC_PIN_SET:
      case IS_PRIVATE:
      case IS_LOGINNAME:
        result = CloudInputScope::Private;
        break;
    }
  }
  CoTaskMemFree(scopes);
  return result;
}

}  // namespace nova
