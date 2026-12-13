#ifndef _CTYPE_H
#define _CTYPE_H
/* ASCII only (the "C" locale) */
#define isdigit(c)  ((unsigned)(c) - '0' < 10u)
#define isspace(c)  ((c) == ' ' || (unsigned)(c) - '\t' < 5u)
#define isupper(c)  ((unsigned)(c) - 'A' < 26u)
#define islower(c)  ((unsigned)(c) - 'a' < 26u)
#define isalpha(c)  (((unsigned)(c) | 32) - 'a' < 26u)
#define isalnum(c)  (isalpha(c) || isdigit(c))
#define isxdigit(c) (isdigit(c) || ((unsigned)(c) | 32) - 'a' < 6u)
#define isprint(c)  ((unsigned)(c) - ' ' < 95u)
#define isgraph(c)  ((unsigned)(c) - '!' < 94u)
#define iscntrl(c)  ((unsigned)(c) < 32u || (c) == 127)
#define ispunct(c)  (isgraph(c) && !isalnum(c))
#define toupper(c)  ((unsigned)(c) - 'a' < 26u ? (c) - 32 : (c))
#define tolower(c)  ((unsigned)(c) - 'A' < 26u ? (c) + 32 : (c))
#endif
