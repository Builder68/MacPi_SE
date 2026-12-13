#ifndef _ASSERT_H
#define _ASSERT_H
/* a failed assert ends the call as a crash would, with the reason in the Pi's log */
void a68_assert_failed(const char *what, const char *file, int line) __attribute__((noreturn));
#endif
#undef assert
#ifdef NDEBUG
#define assert(e) ((void)0)
#else
#define assert(e) ((e) ? (void)0 : a68_assert_failed(#e, __FILE__, __LINE__))
#endif
