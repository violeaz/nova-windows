#include <windows.h>
#include <initguid.h>
#include <NovaCloudInputScope.h>
#include <cassert>
#include <cstdio>
#include <initializer_list>
#include "tsf_scope_stubs.h"

struct Scope : ITfInputScope {
  InputScope value = IS_DEFAULT;
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
    *out = nullptr;
    if (id != IID_IUnknown && id != __uuidof(ITfInputScope)) return E_NOINTERFACE;
    *out = static_cast<ITfInputScope*>(this); AddRef(); return S_OK;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return 2; }
  ULONG STDMETHODCALLTYPE Release() override { return 1; }
  HRESULT STDMETHODCALLTYPE GetInputScopes(InputScope** out, UINT* count) override {
    *out = static_cast<InputScope*>(CoTaskMemAlloc(sizeof(InputScope)));
    **out = value; *count = 1; return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetPhrase(BSTR**, UINT*) override { return E_NOTIMPL; }
  HRESULT STDMETHODCALLTYPE GetRegularExpression(BSTR*) override { return E_NOTIMPL; }
  HRESULT STDMETHODCALLTYPE GetSRGS(BSTR*) override { return E_NOTIMPL; }
  HRESULT STDMETHODCALLTYPE GetXML(BSTR*) override { return E_NOTIMPL; }
};

struct Property : ITfReadOnlyPropertyStub {
  Scope scope;
  ITfRange* expected = nullptr;
  HRESULT result = S_OK;
  bool empty = false;
  HRESULT STDMETHODCALLTYPE GetValue(TfEditCookie cookie, ITfRange* range, VARIANT* out) override {
    assert(cookie == 123 && range == expected); // selection, never document start
    if (FAILED(result)) return result;
    VariantInit(out);
    if (!empty) { out->vt = VT_UNKNOWN; out->punkVal = &scope; scope.AddRef(); }
    return result;
  }
};

struct Context {
  ITfRangeStub selection;
  Property property;
  HRESULT app_result = S_OK, selection_result = S_OK;
  bool granted = false;
  Context() { property.expected = &selection; }
  HRESULT GetAppProperty(REFGUID id, ITfReadOnlyProperty** out) {
    assert(id == GUID_PROP_INPUTSCOPE);
    *out = nullptr;
    if (app_result != S_OK) return app_result;
    *out = &property; property.AddRef(); return S_OK;
  }
  HRESULT GetSelection(TfEditCookie cookie, ULONG index, ULONG count,
                       TF_SELECTION* out, ULONG* fetched) {
    assert(granted && cookie == 123 && index == TF_DEFAULT_SELECTION && count == 1);
    if (FAILED(selection_result)) return selection_result;
    out->range = &selection; selection.AddRef(); *fetched = 1; return S_OK;
  }
};

int main() {
  using State = nova::CloudInputScope;
  Context host;
  // A host which cannot grant a synchronous lock still provides a valid cookie
  // in its later edit callback. No separate RequestEditSession is required.
  host.granted = true;
  assert(nova::ReadCloudInputScope(&host, 123) == State::Allowed);
  host.property.empty = true;
  assert(nova::ReadCloudInputScope(&host, 123) == State::Allowed);
  host.property.empty = false;
  for (auto scope : {IS_PASSWORD, IS_NUMERIC_PASSWORD, IS_NUMERIC_PIN,
                    IS_ALPHANUMERIC_PIN, IS_ALPHANUMERIC_PIN_SET, IS_PRIVATE, IS_LOGINNAME}) {
    host.property.scope.value = scope;
    assert(nova::ReadCloudInputScope(&host, 123) == State::Private);
  }
  host.property.scope.value = IS_DEFAULT;
  host.property.result = E_FAIL;
  assert(nova::ReadCloudInputScope(&host, 123) == State::Unavailable);
  host.property.result = S_OK;
  host.selection_result = TF_E_NOLOCK;
  assert(nova::ReadCloudInputScope(&host, 123) == State::Unavailable);
  host.selection_result = S_OK;
  host.app_result = E_FAIL;
  assert(nova::ReadCloudInputScope(&host, 123) == State::Unavailable);
  host.app_result = E_NOTIMPL;
  assert(nova::ReadCloudInputScope(&host, 123) == State::Allowed);
  assert(host.selection.references == 1 && host.property.references == 1);
  puts("PASS granted edit cookie, selection range, private scopes, missing scope and failed reads");
}
