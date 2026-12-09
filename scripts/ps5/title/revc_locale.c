/*
 * The SDK's libc++ is built for FreeBSD's per-locale libc functions (the *_l
 * family, newlocale, the rune tables). A title's libc does not export them,
 * so reVC gets the "C" locale only: every *_l call ignores its locale.
 */
#include <errno.h>
#include <locale.h>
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

/* Defined under private C names and exported under the libc names, so the
 * SDK headers' own prototypes of these functions don't clash with them. */
#define REVC_LIBC(name) __asm__(#name)
revc_locale_t revc_newlocale(int mask, const char *name, revc_locale_t base) REVC_LIBC(newlocale);
void revc_freelocale(revc_locale_t loc) REVC_LIBC(freelocale);
_RuneLocale *revc___runes_for_locale(revc_locale_t loc, int *mb_sb_limit) REVC_LIBC(__runes_for_locale);
double revc_strtod_l(const char *s, char **end, revc_locale_t l) REVC_LIBC(strtod_l);
float revc_strtof_l(const char *s, char **end, revc_locale_t l) REVC_LIBC(strtof_l);
long double revc_strtold_l(const char *s, char **end, revc_locale_t l) REVC_LIBC(strtold_l);
long long revc_strtoll_l(const char *s, char **end, int base, revc_locale_t l) REVC_LIBC(strtoll_l);
int revc_snprintf_l(char *buf, size_t n, revc_locale_t l, const char *fmt, ...) REVC_LIBC(snprintf_l);
int revc_asprintf_l(char **out, revc_locale_t l, const char *fmt, ...) REVC_LIBC(asprintf_l);
int revc_sscanf_l(const char *s, revc_locale_t l, const char *fmt, ...) REVC_LIBC(sscanf_l);
size_t revc_strftime_l(char *s, size_t max, const char *fmt, const struct tm *tm, revc_locale_t l) REVC_LIBC(strftime_l);
int revc_strcoll_l(const char *a, const char *b, revc_locale_t l) REVC_LIBC(strcoll_l);
size_t revc_strxfrm_l(char *d, const char *s, size_t n, revc_locale_t l) REVC_LIBC(strxfrm_l);
int revc_wcscoll_l(const wchar_t *a, const wchar_t *b, revc_locale_t l) REVC_LIBC(wcscoll_l);
size_t revc_wcsxfrm_l(wchar_t *d, const wchar_t *s, size_t n, revc_locale_t l) REVC_LIBC(wcsxfrm_l);
size_t revc_mbsrtowcs_l(wchar_t *dst, const char **src, size_t len, mbstate_t *ps, revc_locale_t l) REVC_LIBC(mbsrtowcs_l);
void *revc_catopen(const char *name, int flag) REVC_LIBC(catopen);
char *revc_catgets(void *cat, int set, int num, const char *def) REVC_LIBC(catgets);
int revc_catclose(void *cat) REVC_LIBC(catclose);
int revc_utimensat(int fd, const char *path, const struct timespec *times, int flag) REVC_LIBC(utimensat);

/* One non-null handle stands for every locale libc++ asks for. */
static int revc_c_locale;

revc_locale_t revc_newlocale(int mask, const char *name, revc_locale_t base)
{
	(void)mask; (void)name; (void)base;
	return &revc_c_locale;
}

void revc_freelocale(revc_locale_t loc) { (void)loc; }

/* also the title's _DefaultRuneLocale, which its libc doesn't export */
_RuneLocale revc_runes __asm__("_DefaultRuneLocale");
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

_RuneLocale *revc___runes_for_locale(revc_locale_t loc, int *mb_sb_limit)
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

double revc_strtod_l(const char *s, char **end, revc_locale_t l) { (void)l; return strtod(s, end); }
float revc_strtof_l(const char *s, char **end, revc_locale_t l) { (void)l; return strtof(s, end); }
long double revc_strtold_l(const char *s, char **end, revc_locale_t l) { (void)l; return strtold(s, end); }
long long revc_strtoll_l(const char *s, char **end, int base, revc_locale_t l) { (void)l; return strtoll(s, end, base); }

int revc_snprintf_l(char *buf, size_t n, revc_locale_t l, const char *fmt, ...)
{
	(void)l;
	va_list ap;
	va_start(ap, fmt);
	int r = vsnprintf(buf, n, fmt, ap);
	va_end(ap);
	return r;
}

int revc_asprintf_l(char **out, revc_locale_t l, const char *fmt, ...)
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

int revc_sscanf_l(const char *s, revc_locale_t l, const char *fmt, ...)
{
	(void)l;
	va_list ap;
	va_start(ap, fmt);
	int r = vsscanf(s, fmt, ap);
	va_end(ap);
	return r;
}

size_t revc_strftime_l(char *s, size_t max, const char *fmt, const struct tm *tm, revc_locale_t l)
{
	(void)l;
	return strftime(s, max, fmt, tm);
}

int revc_strcoll_l(const char *a, const char *b, revc_locale_t l) { (void)l; return strcmp(a, b); }
size_t revc_strxfrm_l(char *d, const char *s, size_t n, revc_locale_t l)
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
int revc_wcscoll_l(const wchar_t *a, const wchar_t *b, revc_locale_t l) { (void)l; return wcscmp(a, b); }
size_t revc_wcsxfrm_l(wchar_t *d, const wchar_t *s, size_t n, revc_locale_t l)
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
size_t revc_mbsrtowcs_l(wchar_t *dst, const char **src, size_t len, mbstate_t *ps, revc_locale_t l)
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
void *revc_catopen(const char *name, int flag) { (void)name; (void)flag; errno = ENOENT; return (void *)-1; }
char *revc_catgets(void *cat, int set, int num, const char *def) { (void)cat; (void)set; (void)num; return (char *)def; }
int revc_catclose(void *cat) { (void)cat; return 0; }

int revc_utimensat(int fd, const char *path, const struct timespec *times, int flag)
{
	(void)fd; (void)path; (void)times; (void)flag;
	errno = ENOSYS;
	return -1;
}

/* Second batch: what libc++'s ctype and codecvt facets call. */
static unsigned long revc_type_of(int c)
{
	return (c >= 0 && c < _CACHED_RUNES) ? revc___runes_for_locale(NULL, NULL)->__runetype[c] : 0;
}

int revc___mb_cur_max_l(revc_locale_t l) REVC_LIBC(___mb_cur_max_l);
unsigned long revc___runetype_l(int c, revc_locale_t l) REVC_LIBC(___runetype_l);
int revc___tolower_l(int c, revc_locale_t l) REVC_LIBC(___tolower_l);
int revc___toupper_l(int c, revc_locale_t l) REVC_LIBC(___toupper_l);
wint_t revc_btowc_l(int c, revc_locale_t l) REVC_LIBC(btowc_l);
int revc_wctob_l(wint_t c, revc_locale_t l) REVC_LIBC(wctob_l);
int revc_iswctype_l(wint_t c, unsigned long mask, revc_locale_t l) REVC_LIBC(iswctype_l);
void *revc_localeconv_l(revc_locale_t l) REVC_LIBC(localeconv_l);
size_t revc_mbrlen_l(const char *s, size_t n, mbstate_t *ps, revc_locale_t l) REVC_LIBC(mbrlen_l);
size_t revc_mbrtowc_l(wchar_t *pwc, const char *s, size_t n, mbstate_t *ps, revc_locale_t l) REVC_LIBC(mbrtowc_l);
int revc_mbtowc_l(wchar_t *pwc, const char *s, size_t n, revc_locale_t l) REVC_LIBC(mbtowc_l);
size_t revc_mbsnrtowcs_l(wchar_t *dst, const char **src, size_t nms, size_t len, mbstate_t *ps, revc_locale_t l) REVC_LIBC(mbsnrtowcs_l);
size_t revc_wcrtomb_l(char *s, wchar_t wc, mbstate_t *ps, revc_locale_t l) REVC_LIBC(wcrtomb_l);
size_t revc_wcsnrtombs_l(char *dst, const wchar_t **src, size_t nwc, size_t len, mbstate_t *ps, revc_locale_t l) REVC_LIBC(wcsnrtombs_l);
unsigned long long revc_strtoull_l(const char *s, char **end, int base, revc_locale_t l) REVC_LIBC(strtoull_l);
char *revc_nl_langinfo(int item) REVC_LIBC(nl_langinfo);
int revc_klog_printf(const char *fmt, ...) REVC_LIBC(klog_printf);

int revc___mb_cur_max_l(revc_locale_t l) { (void)l; return 1; }
unsigned long revc___runetype_l(int c, revc_locale_t l) { (void)l; return revc_type_of(c); }
int revc___tolower_l(int c, revc_locale_t l) { (void)l; return (c >= 'A' && c <= 'Z') ? c + 32 : c; }
int revc___toupper_l(int c, revc_locale_t l) { (void)l; return (c >= 'a' && c <= 'z') ? c - 32 : c; }
wint_t revc_btowc_l(int c, revc_locale_t l) { (void)l; return (c >= 0 && c < 256) ? (wint_t)c : WEOF; }
int revc_wctob_l(wint_t c, revc_locale_t l) { (void)l; return c < 256 ? (int)c : EOF; }
int revc_iswctype_l(wint_t c, unsigned long mask, revc_locale_t l) { (void)l; return (revc_type_of((int)c) & mask) != 0; }
void *revc_localeconv_l(revc_locale_t l) { (void)l; return localeconv(); }

size_t revc_mbrtowc_l(wchar_t *pwc, const char *s, size_t n, mbstate_t *ps, revc_locale_t l)
{
	(void)ps; (void)l;
	if(s == NULL)
		return 0;
	if(n == 0)
		return (size_t)-2;
	if(pwc)
		*pwc = (unsigned char)*s;
	return *s ? 1 : 0;
}

size_t revc_mbrlen_l(const char *s, size_t n, mbstate_t *ps, revc_locale_t l)
{
	return revc_mbrtowc_l(NULL, s, n, ps, l);
}

int revc_mbtowc_l(wchar_t *pwc, const char *s, size_t n, revc_locale_t l)
{
	if(s == NULL)
		return 0;
	if(n == 0)
		return -1;
	return (int)revc_mbrtowc_l(pwc, s, n, NULL, l);
}

size_t revc_mbsnrtowcs_l(wchar_t *dst, const char **src, size_t nms, size_t len, mbstate_t *ps, revc_locale_t l)
{
	(void)ps; (void)l;
	const unsigned char *s = (const unsigned char *)*src;
	size_t i = 0;
	for(; i < nms && (!dst || i < len); i++){
		if(dst)
			dst[i] = s[i];
		if(s[i] == '\0'){
			if(dst)
				*src = NULL;
			return i;
		}
	}
	if(dst)
		*src = (const char *)(s + i);
	return i;
}

size_t revc_wcrtomb_l(char *s, wchar_t wc, mbstate_t *ps, revc_locale_t l)
{
	(void)ps; (void)l;
	if(s == NULL)
		return 1;
	if((unsigned long)wc > 255){
		errno = EILSEQ;
		return (size_t)-1;
	}
	*s = (char)wc;
	return 1;
}

size_t revc_wcsnrtombs_l(char *dst, const wchar_t **src, size_t nwc, size_t len, mbstate_t *ps, revc_locale_t l)
{
	(void)ps; (void)l;
	const wchar_t *s = *src;
	size_t i = 0;
	for(; i < nwc && (!dst || i < len); i++){
		if((unsigned long)s[i] > 255){
			errno = EILSEQ;
			if(dst)
				*src = s + i;
			return (size_t)-1;
		}
		if(dst)
			dst[i] = (char)s[i];
		if(s[i] == L'\0'){
			if(dst)
				*src = NULL;
			return i;
		}
	}
	if(dst)
		*src = s + i;
	return i;
}

unsigned long long revc_strtoull_l(const char *s, char **end, int base, revc_locale_t l) { (void)l; return strtoull(s, end, base); }
char *revc_nl_langinfo(int item) { (void)item; return (char *)""; }

/* The payload SDK's kernel-log printf: a title only has its own log file. */
int revc_klog_printf(const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	int r = vfprintf(stderr, fmt, ap);
	va_end(ap);
	return r;
}

int revc___mb_cur_max(void) REVC_LIBC(___mb_cur_max);
int revc___mb_cur_max(void) { return 1; }

int revc_klog_puts(const char *s) REVC_LIBC(klog_puts);
int revc_klog_puts(const char *s) { return fputs(s, stderr); }

char *revc_strsignal(int sig) REVC_LIBC(strsignal);
char *revc_strsignal(int sig)
{
	static char buf[32];
	snprintf(buf, sizeof(buf), "signal %d", sig);
	return buf;
}

__attribute__((constructor(101))) static void revc_runes_init(void)
{
	revc___runes_for_locale(NULL, NULL);
}
