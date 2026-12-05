/* assert.h -- diagnostics (C99 7.2) */
#undef assert

#ifdef NDEBUG
#define assert(expr) ((void)0)
#else
#if defined(__APPLE__)
extern void __assert_rtn(const char *func, const char *file, int line, const char *expr);
#define assert(expr) \
    ((expr) ? (void)0 : __assert_rtn(__func__, __FILE__, __LINE__, #expr))
#else
extern void __assert_fail(const char *expr, const char *file, unsigned int line,
                          const char *func);
#define assert(expr) \
    ((expr) ? (void)0 : __assert_fail(#expr, __FILE__, __LINE__, __func__))
#endif
#endif
