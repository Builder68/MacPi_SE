/* libtest.c - the SDK's C library under test (dual_test.sh, mkdual.py --libc --arm-only). MPL-2.0.
 * Files through the Mac's asks (text and binary, append, seek, fgets, fscanf, remove), malloc with blocks from
 * the Mac, realloc, qsort, strings, printf, the maths functions, and globals kept from one call to the next. */
#include "a68dual.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <ctype.h>
#include <errno.h>

static uint32_t calls;

static int cmp_u32(const void *a, const void *b)
{
	uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
	return x < y ? -1 : x > y;
}

/* 0 when every step works, else the number of the first that did not; a note in out */
A68_DUAL uint32_t lt_files(char *out A68_BYTES(n), uint32_t n)
{
	FILE *f;
	char line[100], word[32];
	int a = 0, i;
	float x = 0;
	long len;
	unsigned char raw[64];
	f = fopen("lt_out.txt", "w");
	if (!f) return 1;
	for (i = 0; i < 3; i++)
		fprintf(f, "%d %s %.3f\n", i * 7, i == 1 ? "two" : "word", i * 0.5);
	if (fclose(f)) return 2;
	f = fopen("lt_out.txt", "a");
	if (!f) return 3;
	fputs("last line\n", f);
	fclose(f);
	f = fopen("lt_out.txt", "r");
	if (!f) return 4;
	if (!fgets(line, sizeof line, f) || strcmp(line, "0 word 0.000\n")) return 5;
	if (fscanf(f, "%d %31s %f", &a, word, &x) != 3 || a != 7 || strcmp(word, "two") || x != 0.5f) return 6;
	fgets(line, sizeof line, f);                    /* the rest of line 2 */
	fgets(line, sizeof line, f);
	if (!fgets(line, sizeof line, f) || strcmp(line, "last line\n")) return 7;
	if (fgets(line, sizeof line, f) || !feof(f)) return 8;
	if (fseek(f, 0, SEEK_END) || (len = ftell(f)) != 13 + 12 + 14 + 10) return 9;
	fclose(f);
	f = fopen("lt_out.txt", "rb");                  /* binary: the Mac's own line ends */
	if (!f || fread(raw, 1, 13, f) != 13 || raw[12] != '\r') return 10;
	fclose(f);
	f = fopen("lt_bin.dat", "w+b");                 /* binary, written, sought, read back, more than a box */
	if (!f) return 11;
	{
		uint32_t *big = malloc(100000 * 4), k;
		if (!big) return 12;
		for (k = 0; k < 100000; k++) big[k] = k * 2654435761u;
		if (fwrite(big, 4, 100000, f) != 100000) return 13;
		memset(big, 0, 400000);
		if (fseek(f, 4 * 50000, SEEK_SET) || fread(big, 4, 10, f) != 10 || big[3] != 50003u * 2654435761u) return 14;
		rewind(f);
		if (fread(big, 4, 100000, f) != 100000) return 15;
		for (k = 0; k < 100000; k++)
			if (big[k] != k * 2654435761u) return 16;
		free(big);
	}
	fclose(f);
	if (remove("lt_bin.dat") || fopen("lt_bin.dat", "rb") || errno != ENOENT) return 17;
	if (fopen("no/such/folder/file", "r")) return 18;
	snprintf(out, n, "files ok, %ld bytes, %s", len, strerror(ENOENT));
	printf("lt_files: %s\n", out);
	return 0;
}

A68_DUAL uint32_t lt_memory(uint32_t count, uint32_t seed)
{
	char **p = malloc(count * sizeof *p);
	uint32_t *v, i;
	if (!p) return 1;
	srand(seed);
	for (i = 0; i < count; i++) {
		size_t sz = (size_t)(i % 7 == 0 ? 70000 + i : 16 + i * 3);
		p[i] = malloc(sz);
		if (!p[i]) return 2;
		memset(p[i], (int)(i & 0xff), sz);
	}
	for (i = 0; i < count; i += 2) {
		free(p[i]);
		p[i] = NULL;
	}
	for (i = 1; i < count; i += 2) {
		size_t sz = (size_t)(i % 7 == 0 ? 70000 + i : 16 + i * 3);
		if ((unsigned char)p[i][sz - 1] != (i & 0xff)) return 3;
		p[i] = realloc(p[i], sz * 2);
		if (!p[i] || (unsigned char)p[i][sz - 1] != (i & 0xff)) return 4;
	}
	for (i = 1; i < count; i += 2)
		free(p[i]);
	free(p);
	v = calloc(count, sizeof *v);
	if (!v || v[count - 1]) return 5;
	for (i = 0; i < count; i++) v[i] = (uint32_t)rand() * 31u + i;
	qsort(v, count, sizeof *v, cmp_u32);
	for (i = 1; i < count; i++)
		if (v[i - 1] > v[i]) return 6;
	if (!bsearch(&v[count / 3], v, count, sizeof *v, cmp_u32)) return 7;
	free(v);
	{
		char s[] = "alpha, beta;gamma", *t = strdup(s), *w;
		int k = 0;
		for (w = strtok(t, ",; "); w; w = strtok(NULL, ",; ")) k++;
		if (k != 3 || strtoul("ff", NULL, 16) != 255 || atol("-12") != -12 || !isalpha('q') || isxdigit('g')) return 8;
		free(t);
	}
	return 0;
}

/* f(x) for function number which, to compare with the 68k's own library */
A68_DUAL double lt_math(uint32_t which, double x)
{
	switch (which) {
	case 0: return sin(x);
	case 1: return cos(x);
	case 2: return exp(x);
	case 3: return log(x);
	case 4: return pow(x, 1.7);
	case 5: return atan2(x, 0.3);
	case 6: return fmod(x, 0.7);
	case 7: return asin(x / 4);
	case 8: return tanh(x);
	case 9: return log10(x);
	case 10: { int e; double m = frexp(x, &e); return ldexp(m, e) - x; }
	case 11: { char b[40]; snprintf(b, sizeof b, "%.6g", x); return strtod(b, NULL); }
	}
	return 0;
}

/* globals last between calls (--arm-only) */
A68_DUAL uint32_t lt_calls(void)
{
	return ++calls;
}
