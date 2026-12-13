#ifndef _CTYPE_H
#define _CTYPE_H
#define isdigit(c) ((unsigned)(c) - '0' < 10u)
#define isspace(c) ((c) == ' ' || (unsigned)(c) - '\t' < 5u)
#define toupper(c) ((unsigned)(c) - 'a' < 26u ? (c) - 32 : (c))
#define tolower(c) ((unsigned)(c) - 'A' < 26u ? (c) + 32 : (c))
#endif
