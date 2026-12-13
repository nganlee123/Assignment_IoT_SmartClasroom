#pragma once
// Uses secrets.h when it exists (git-ignored); otherwise falls back to secrets.h.example so the project
// still compiles on a fresh clone (the placeholder token will of course not connect to CoreIOT).
#if __has_include("secrets.h")
#include "secrets.h"
#else
#warning "gateway/include/secrets.h not found: using secrets.h.example. Copy it to secrets.h and fill in the token."
#include "secrets.h.example"
#endif
