#pragma once

#define WEASEL_CODE_NAME "Weasel"
#define WEASEL_REG_KEY L"Software\\Nova"
#define RIME_REG_KEY L"Software\\Nova"

#define STRINGIZE(x) #x
#define VERSION_STR(x) STRINGIZE(x)
#define WEASEL_VERSION VERSION_STR(FILE_VERSION)
#define WEASEL_PRODUCT_VERSION VERSION_STR(PRODUCT_VERSION)
