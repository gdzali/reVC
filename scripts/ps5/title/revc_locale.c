/*
 * The SDK's libc++ is built for FreeBSD's per-locale libc functions (the *_l
 * family, newlocale, the rune tables). A title's libc does not export them,
 * so reVC gets the "C" locale only: every *_l call ignores its locale.
 */
#include <errno.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <wchar.h>
#include <runetype.h>
#include <_ctype.h>

typedef void *revc_locale_t;

/* One non-null handle stands for every locale libc++ asks for. */
static int revc_c_locale;

revc_locale_t newlocale(int mask, const char *name, revc_locale_t base)
{
	(void)mask; (void)name; (void)base;
	return &revc_c_locale;
}

void freelocale(revc_locale_t loc) { (void)loc; }

static _RuneLocale revc_runes;
static int revc_runes_ready;

static unsigned long revc_ctype(int c)
{
	unsigned long t = 0;
	if(c < 0 || c > 127)
		return 0;
	if(c < 32 || c == 127) t |= _CTYPE_C;
	if(c == ' ' || (c >= '\t' && c <= '\r')) t |= _CTYPE_S;
	if(c == ' ' || c == '\t') t |= _CTYPE_B;
	if(c >= 32 && c < 127) t |= _CTYPE_R | _CTYPE_SW1;
	if(c > 32 && c < 127) t |= _CTYPE_G;
	if(c >= 'A' && c <= 'Z') t |= _CTYPE_U | _CTYPE_A;
	if(c >= 'a' && c <= 'z') t |= _CTYPE_L | _CTYPE_A;
	if(c >= '0' && c <= '9') t |= _CTYPE_D | _CTYPE_N | _CTYPE_X;
	if((c >= 'A' && c <= 'F') || (c >= 'a' && c <= 'f')) t |= _CTYPE_X;
	if((t & _CTYPE_G) && !(t & (_CTYPE_A | _CTYPE_D))) t |= _CTYPE_P;
	return t;
}

_RuneLocale *__runes_for_locale(revc_locale_t loc, int *mb_sb_limit)
{
	(void)loc;
	if(!revc_runes_ready){
		memcpy(revc_runes.__magic, "RuneMagi", 8);
		strcpy(revc_runes.__encoding, "NONE");
		revc_runes.__invalid_rune = 0xFFFD;
		for(int c = 0; c < _CACHED_RUNES; c++){
			revc_runes.__runetype[c] = revc_ctype(c);
			revc_runes.__maplower[c] = (c >= 'A' && c <= 'Z') ? c + 32 : c;
			revc_runes.__mapupper[c] = (c >= 'a' && c <= 'z') ? c - 32 : c;
		}
		revc_runes_ready = 1;
	}
	if(mb_sb_limit)
		*mb_sb_limit = 128;
	return &revc_runes;
}

double strtod_l(const char *s, char **end, revc_locale_t l) { (void)l; return strtod(s, end); }
float strtof_l(const char *s, char **end, revc_locale_t l) { (void)l; return strtof(s, end); }
long double strtold_l(const char *s, char **end, revc_locale_t l) { (void)l; return strtold(s, end); }
long long strtoll_l(const char *s, char **end, int base, revc_locale_t l) { (void)l; return strtoll(s, end, base); }

int snprintf_l(char *buf, size_t n, revc_locale_t l, const char *fmt, ...)
{
	(void)l;
	va_list ap;
	va_start(ap, fmt);
	int r = vsnprintf(buf, n, fmt, ap);
	va_end(ap);
	return r;
}

int asprintf_l(char **out, revc_locale_t l, const char *fmt, ...)
{
	(void)l;
	va_list ap, ap2;
	va_start(ap, fmt);
	va_copy(ap2, ap);
	int n = vsnprintf(NULL, 0, fmt, ap);
	va_end(ap);
	*out = NULL;
	if(n >= 0 && (*out = malloc((size_t)n + 1)) != NULL)
		vsnprintf(*out, (size_t)n + 1, fmt, ap2);
	else
		n = -1;
	va_end(ap2);
	return n;
}

int sscanf_l(const char *s, revc_locale_t l, const char *fmt, ...)
{
	(void)l;
	va_list ap;
	va_start(ap, fmt);
	int r = vsscanf(s, fmt, ap);
	va_end(ap);
	return r;
}

size_t strftime_l(char *s, size_t max, const char *fmt, const struct tm *tm, revc_locale_t l)
{
	(void)l;
	return strftime(s, max, fmt, tm);
}

int strcoll_l(const char *a, const char *b, revc_locale_t l) { (void)l; return strcmp(a, b); }
size_t strxfrm_l(char *d, const char *s, size_t n, revc_locale_t l)
{
	(void)l;
	size_t len = strlen(s);
	if(n > 0){
		size_t c = len < n - 1 ? len : n - 1;
		memcpy(d, s, c);
		d[c] = '\0';
	}
	return len;
}
int wcscoll_l(const wchar_t *a, const wchar_t *b, revc_locale_t l) { (void)l; return wcscmp(a, b); }
size_t wcsxfrm_l(wchar_t *d, const wchar_t *s, size_t n, revc_locale_t l)
{
	(void)l;
	size_t len = wcslen(s);
	if(n > 0){
		size_t c = len < n - 1 ? len : n - 1;
		wmemcpy(d, s, c);
		d[c] = L'\0';
	}
	return len;
}

/* "C" locale: bytes are characters. */
size_t mbsrtowcs_l(wchar_t *dst, const char **src, size_t len, mbstate_t *ps, revc_locale_t l)
{
	(void)ps; (void)l;
	const unsigned char *s = (const unsigned char *)*src;
	size_t i = 0;
	for(;; i++){
		if(dst && i >= len)
			break;
		if(dst)
			dst[i] = s[i];
		if(s[i] == '\0'){
			if(dst)
				*src = NULL;
			return i;
		}
	}
	*src = (const char *)(s + i);
	return i;
}

/* No message catalogs on a title. */
void *catopen(const char *name, int flag) { (void)name; (void)flag; errno = ENOENT; return (void *)-1; }
char *catgets(void *cat, int set, int num, const char *def) { (void)cat; (void)set; (void)num; return (char *)def; }
int catclose(void *cat) { (void)cat; return 0; }

struct timespec;
int utimensat(int fd, const char *path, const struct timespec *times, int flag)
{
	(void)fd; (void)path; (void)times; (void)flag;
	errno = ENOSYS;
	return -1;
}
