/* Stringize, paste and variadic edge cases. */
#define S(x) #x
#define XS(x) S(x)
#define P(a, b) a##b
#define EMPTY
#define CALL(f, ...) f(__VA_ARGS__)
#define NAME value

S(a b) S(  spaced   out  ) S("quoted \n") S('c') S(EMPTY)
XS(NAME) S(NAME)
P(N, AME) P(1, 2) P(+, +) P(EMPTY, x)
CALL(f, 1, 2, 3)
CALL(f)
S(1 + 2 * 3)
S(a /* comment */ b)
