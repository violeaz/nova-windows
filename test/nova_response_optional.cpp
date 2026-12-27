#include <windows.h>
#include <ResponseParser.h>
#include <cassert>
#include <cstdio>

// Candidate refreshes intentionally omit commit/config destinations. Every
// response field must check its own optional output, independent of context.
static int check_responses() {
  for (unsigned mask = 0; mask < 32; ++mask) {
    std::wstring commit;
    weasel::Context context;
    weasel::Status status;
    weasel::Config config;
    weasel::UIStyle style;
    weasel::ResponseParser parser(mask & 1 ? &commit : nullptr,
        mask & 2 ? &context : nullptr, mask & 4 ? &status : nullptr,
        mask & 8 ? &config : nullptr, mask & 16 ? &style : nullptr);
    for (unsigned update = 0; update < 64; ++update) {
      wchar_t response[] = L"action=commit,ctx,status,config\n"
          L"commit=literal\nctx.preedit=preview\nstatus.composing=1\n"
          L"config.inline_preedit=1\n.\n";
      config.inline_preedit = false;
      assert(parser(response, static_cast<UINT>(wcslen(response))));
      if (mask & 1) assert(commit == L"literal");
      if (mask & 2) assert(context.preedit.str == L"preview");
      if (mask & 4) assert(status.composing);
      if (mask & 8) assert(config.inline_preedit);
      parser.Feed(L"config.inline_preedit=0");
      if (mask & 8) assert(!config.inline_preedit);
    }
  }
  puts("PASS optional response outputs and repeated candidate refresh");
  return 0;
}

int main() {
  // Keep the pre-fix regression a controlled failure instead of opening the
  // Windows crash dialog during the negative control.
  __try { return check_responses(); }
  __except(EXCEPTION_EXECUTE_HANDLER) {
    fprintf(stderr, "FAIL response parser exception 0x%08lX\n", GetExceptionCode());
    return 1;
  }
}
