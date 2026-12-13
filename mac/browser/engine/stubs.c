/* SPDX-License-Identifier: GPL-2.0-only
 *
 * mac/browser/engine/stubs.c - what NetSurf's core links to but Aurora68 Browser leaves out: PDF export (the
 * default "PDF password" handler calls it) and zlib's file reading (messages_add_from_file; the engine loads
 * its messages from memory, messages_add_from_inline).
 */
#include <stddef.h>
#include "utils/errors.h"
#include "desktop/save_pdf.h"

nserror save_pdf(const char *path)
{
	(void)path;
	return NSERROR_NOT_IMPLEMENTED;
}

typedef void *gzFile;
gzFile gzopen(const char *path, const char *mode);
char *gzgets(gzFile f, char *buf, int len);
int gzclose(gzFile f);

gzFile gzopen(const char *path, const char *mode)
{
	(void)path;
	(void)mode;
	return NULL;
}

char *gzgets(gzFile f, char *buf, int len)
{
	(void)f;
	(void)buf;
	(void)len;
	return NULL;
}

int gzclose(gzFile f)
{
	(void)f;
	return 0;
}
