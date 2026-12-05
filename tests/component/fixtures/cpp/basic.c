/* Basic preprocessing: object-like macros, conditionals, __LINE__. */
#define VERSION 2
#define GREETING "hello"

#if VERSION >= 2
const char *greeting = GREETING;
#else
const char *greeting = "old";
#endif

#ifndef GUARD
#define GUARD
int guarded;
#endif

#ifdef GUARD
int still_guarded;
#endif

#undef VERSION
#ifdef VERSION
int removed;
#else
int gone;
#endif

int line = __LINE__;
