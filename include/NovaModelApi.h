#pragma once

namespace nova {

// Versioned Rime custom API from the nova_lm module.
enum class ModelStatus : int {
  Waiting, Loading, Cpu, Gpu, CpuFallback, Failed, Unavailable,
};

struct ModelApi {
  int data_size;
  void (*reload)(bool gpu);
  ModelStatus (*status)();
};

}  // namespace nova
