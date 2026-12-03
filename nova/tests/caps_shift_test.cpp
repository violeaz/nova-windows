// include/NovaCapsShift.h 的测试，用例和 nova-macos 的 CapsShiftTap 测试一样。在 Mac 上：
//   clang++ -std=c++17 -Iinclude nova/tests/caps_shift_test.cpp -o /tmp/caps && /tmp/caps
#include <NovaCapsShift.h>

#include <cstdio>
#include <cstdlib>

using nova::CapsShiftTap;

static int failures = 0;
#define EXPECT(cond)                                         \
  do {                                                       \
    if (!(cond)) {                                           \
      std::printf("FAIL line %d: %s\n", __LINE__, #cond);    \
      ++failures;                                            \
    }                                                        \
  } while (0)

// 按下、松开一个 Shift；返回松开时的动作。
static CapsShiftTap::Action tap(CapsShiftTap& t, CapsShiftTap::Key key, uint64_t down, uint64_t up,
                                bool caps = true, bool enabled = true) {
  t.modifier(key, true, false, caps, enabled, down);
  return t.modifier(key, false, false, caps, enabled, up);
}

int main() {
  using A = CapsShiftTap;
  {
    A t;  // 单按左 Shift
    EXPECT(tap(t, A::kLeftShift, 1000, 1100) == A::kCapsOffToChinese);
    EXPECT(!t.pending());
  }
  {
    A t;  // 单按右 Shift
    EXPECT(tap(t, A::kRightShift, 1000, 1100) == A::kCapsOffToChinese);
  }
  {
    A t;  // 大写锁定没开：什么都不做
    EXPECT(tap(t, A::kLeftShift, 1000, 1100, false) == A::kPassThrough);
    EXPECT(!t.pending());
  }
  {
    A t;  // 设置没打开
    EXPECT(tap(t, A::kLeftShift, 1000, 1100, true, false) == A::kPassThrough);
    EXPECT(!t.pending());
  }
  {
    A t;  // 按住 500ms 以上
    EXPECT(tap(t, A::kLeftShift, 1000, 1500) == A::kPassThrough);
    EXPECT(tap(t, A::kLeftShift, 2000, 2499) == A::kCapsOffToChinese);
  }
  {
    A t;  // Shift+字母
    t.modifier(A::kLeftShift, true, false, true, true, 1000);
    t.key_down();
    EXPECT(t.modifier(A::kLeftShift, false, false, true, true, 1100) == A::kPassThrough);
    // 下一次单按照常生效
    EXPECT(tap(t, A::kLeftShift, 2000, 2100) == A::kCapsOffToChinese);
  }
  {
    A t;  // 按着 Shift 时按 Ctrl
    t.modifier(A::kLeftShift, true, false, true, true, 1000);
    t.modifier(A::kOther, true, true, true, true, 1010);
    t.modifier(A::kOther, true, false, true, true, 1020);
    EXPECT(t.modifier(A::kLeftShift, false, false, true, true, 1100) == A::kPassThrough);
  }
  {
    A t;  // Ctrl 按着时按 Shift：不开始
    t.modifier(A::kLeftShift, true, true, true, true, 1000);
    EXPECT(!t.pending());
    EXPECT(t.modifier(A::kLeftShift, false, true, true, true, 1100) == A::kPassThrough);
  }
  {
    A t;  // 两个 Shift：左按下、右按下、右松开、左松开
    t.modifier(A::kLeftShift, true, false, true, true, 1000);
    t.modifier(A::kRightShift, true, false, true, true, 1010);
    EXPECT(t.modifier(A::kRightShift, false, false, true, true, 1020) == A::kPassThrough);
    EXPECT(t.modifier(A::kLeftShift, false, false, true, true, 1030) == A::kPassThrough);
    EXPECT(!t.pending());
  }
  {
    A t;  // 两个 Shift：左按下、右按下、左松开（还有右按着）、右松开
    t.modifier(A::kLeftShift, true, false, true, true, 1000);
    t.modifier(A::kRightShift, true, false, true, true, 1010);
    EXPECT(t.modifier(A::kLeftShift, true, false, true, true, 1020) == A::kPassThrough);
    EXPECT(t.modifier(A::kRightShift, false, false, true, true, 1030) == A::kPassThrough);
    EXPECT(!t.pending());
  }
  {
    A t;  // 按着 Shift 时大写锁定变了（比如按了 Caps Lock）
    t.modifier(A::kLeftShift, true, false, true, true, 1000);
    t.modifier(A::kOther, true, false, false, true, 1010);
    EXPECT(t.modifier(A::kLeftShift, false, false, false, true, 1100) == A::kPassThrough);
  }
  {
    A t;  // 按下后松开前大写锁定被别处关掉了
    t.modifier(A::kLeftShift, true, false, true, true, 1000);
    EXPECT(t.modifier(A::kLeftShift, false, false, false, true, 1100) == A::kPassThrough);
  }
  if (failures) {
    std::printf("%d failures\n", failures);
    return 1;
  }
  std::printf("caps shift: all passed\n");
  return 0;
}
