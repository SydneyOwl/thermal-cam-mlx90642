#pragma once

// Keep both translations at the call site, including static initializers.
// The preprocessor discards the other language before compilation.
#ifdef MLX_UI_EN
#define TR(zh, en) en
#else
#define TR(zh, en) zh
#endif
