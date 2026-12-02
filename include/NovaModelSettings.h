#pragma once

#include <windows.h>
#include <NovaModelApi.h>
#include <WeaselConstants.h>

namespace nova {

inline bool model_gpu() {
  DWORD gpu = 0, bytes = sizeof(gpu);
  return RegGetValueW(HKEY_CURRENT_USER, WEASEL_REG_KEY, L"NovaModelGpu",
                      RRF_RT_REG_DWORD, nullptr, &gpu, &bytes) == ERROR_SUCCESS &&
         gpu != 0;
}

inline bool set_model_gpu(bool gpu) {
  const DWORD value = gpu ? 1 : 0;
  return RegSetKeyValueW(HKEY_CURRENT_USER, WEASEL_REG_KEY, L"NovaModelGpu",
                         REG_DWORD, &value, sizeof(value)) == ERROR_SUCCESS;
}

inline ModelStatus model_status() {
  DWORD status = 0, bytes = sizeof(status);
  if (RegGetValueW(HKEY_CURRENT_USER, WEASEL_REG_KEY, L"NovaModelStatus",
                   RRF_RT_REG_DWORD, nullptr, &status, &bytes) == ERROR_SUCCESS &&
      status <= static_cast<DWORD>(ModelStatus::Unavailable))
    return static_cast<ModelStatus>(status);
  return ModelStatus::Waiting;
}

inline void set_model_status(ModelStatus status) {
  const DWORD value = static_cast<DWORD>(status);
  RegSetKeyValueW(HKEY_CURRENT_USER, WEASEL_REG_KEY, L"NovaModelStatus",
                  REG_DWORD, &value, sizeof(value));
}

}  // namespace nova
