/**\file lib/p5/p5file.c
  p5 file handles on top of the core PNFile (unbuffered fd IO): 2/3-arg open,
  <FH> readline, eof, print/say FH LIST and close.

  The core PNFile has no read buffer; p5 readline keeps its pending bytes in a
  side table indexed by file descriptor, released by p5close or when the fd is
  reopened.

  (c) 2026 perl11.com */
#include <stdio.h>
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <time.h>
#include <dirent.h>
#ifndef _WIN32
# include <glob.h>
#endif
#ifndef _WIN32
# include <sys/file.h>
# include <sys/wait.h>
#endif
#include <sys/time.h>
#ifdef _WIN32
# include <utime.h>
# include <io.h> /* _pipe */
#endif
#include "p5.h"
#ifndef _WIN32
#include <pwd.h>
#include <grp.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/resource.h>
#include <sys/utsname.h>
#endif
#ifdef _WIN32 /* no setuid/sticky bits, symlinks, sockets, fifos or uids in the mingw stat */
# ifndef S_ISUID
#  define S_ISUID 0
#  define S_ISGID 0
#  define S_ISVTX 0
# endif
# ifndef S_ISLNK
#  define S_ISLNK(m) 0
# endif
# ifndef S_ISSOCK
#  define S_ISSOCK(m) 0
# endif
# ifndef S_ISFIFO
#  define S_ISFIFO(m) (((m) & S_IFMT) == _S_IFIFO)
# endif
# ifndef S_ISBLK
#  define S_ISBLK(m) 0
# endif
# define lstat stat
# define geteuid() 0
# ifndef R_OK
#  define R_OK 4
#  define W_OK 2
#  define X_OK 0
# endif
#endif

#ifndef O_BINARY
# define O_BINARY 0   /* windows: no CRLF translation */
#endif

struct p5buf { char *b; long len, pos, lines; int utf8; /* the :utf8 / :encoding(UTF-8) layer */ };
static struct p5buf *p5bufs;
static int p5nbufs;
/* open(FH, MODE, \$buf) for writing: the scalar reference of the in-memory file at fd (rooted, cleared when the fd is
   reopened); p5_memsync copies the file back into the scalar */
#define P5_MEMFDS 64
static PN p5_memrefs[P5_MEMFDS];

/* the (cleared) read buffer of fd */
static struct p5buf *p5_buf(int fd, int clear) {
  if (fd >= p5nbufs) {
    int n = fd + 16;
    p5bufs = realloc(p5bufs, n * sizeof *p5bufs);
    if (!p5bufs) potion_allocation_error();
    memset(p5bufs + p5nbufs, 0, (n - p5nbufs) * sizeof *p5bufs);
    p5nbufs = n;
  }
  if (clear) {
    free(p5bufs[fd].b);
    memset(&p5bufs[fd], 0, sizeof p5bufs[fd]);
    if (fd < P5_MEMFDS) p5_memrefs[fd] = PN_NIL;
  }
  return &p5bufs[fd];
}
/* ---- bytes and characters (p5.h): only in p5 mode, p6 uses the same handles with UTF-8 text ---- */
static int p5_hi(const char *s, size_t n) { size_t i; for (i = 0; i < n; i++) if ((unsigned char)s[i] & 0x80) return 1; return 0; }
PN p5_chars(Potion *P, const char *b, size_t n) {
  char *o;
  size_t i, k = 0;
  PN r;
  if (PN_SYNTAX(P) != MODE_P2 || !p5_hi(b, n)) return potion_str2(P, b, n);
  o = malloc(2 * n + 1);
  if (!o) potion_allocation_error();
  for (i = 0; i < n; i++) {
    unsigned char c = (unsigned char)b[i];
    if (c < 0x80) o[k++] = (char)c; else { o[k++] = (char)(0xC0 | c >> 6); o[k++] = (char)(0x80 | (c & 0x3F)); }
  }
  r = potion_str2(P, o, k);
  free(o);
  return r;
}
/* S[0..N] to O (may be S): the characters as bytes; -1 when one is beyond U+FF or S is no UTF-8 */
static long p5_down(const char *s, size_t n, char *o) {
  size_t i, k = 0;
  for (i = 0; i < n; i++) {
    unsigned char c = (unsigned char)s[i];
    if (c < 0x80) { if (o) o[k] = (char)c; k++; }
    else if ((c == 0xC2 || c == 0xC3) && i + 1 < n && ((unsigned char)s[i + 1] & 0xC0) == 0x80) { if (o) o[k] = (char)(c << 6 | ((unsigned char)s[i + 1] & 0x3F)); k++; i++; }
    else return -1;
  }
  return (long)k;
}
char *p5_octets(Potion *P, PN s, size_t *n, int *wide) {
  char *o;
  long k;
  s = p5_tostr(P, s);
  *n = PN_STR_LEN(s);
  o = malloc(*n + 1);
  if (!o) potion_allocation_error();
  if (wide) *wide = 0;
  if (PN_SYNTAX(P) == MODE_P2 && p5_hi(PN_STR_PTR(s), *n)) {
    k = p5_down(PN_STR_PTR(s), *n, o);
    if (k >= 0) *n = (size_t)k;
    else { if (wide) *wide = 1; memcpy(o, PN_STR_PTR(s), *n); }
  } else memcpy(o, PN_STR_PTR(s), *n);
  o[*n] = 0;
  return o;
}
PN p5_bytes(Potion *P, PN s) {
  char *o;
  size_t n;
  int wide;
  PN r;
  if (PN_IS_PTR(s) && PN_TYPE(s) == PN_TBYTES) return potion_fwd(s);
  s = p5_tostr(P, s);
  if (PN_SYNTAX(P) != MODE_P2 || !p5_hi(PN_STR_PTR(s), PN_STR_LEN(s))) return s;
  o = p5_octets(P, s, &n, &wide);
  r = wide ? s : potion_byte_str2(P, o, n);
  free(o);
  return r;
}
const char *p5_cstr(Potion *P, PN s) {
  static char *ring[8];
  static int at;
  size_t n;
  at = (at + 1) % 8;
  free(ring[at]);
  return ring[at] = p5_octets(P, s, &n, NULL);
}
void p5_fputs(Potion *P, PN s, FILE *f) { /* STDERR / STDOUT, with the layer of its handle */
  size_t n;
  int fd = fileno(f);
  if (fd >= 0 && fd < p5nbufs && p5bufs[fd].utf8) { s = p5_tostr(P, s); fwrite(PN_STR_PTR(s), 1, PN_STR_LEN(s), f); return; }
  { char *o = p5_octets(P, s, &n, NULL); fwrite(o, 1, n, f); free(o); }
}
/* N bytes read from fd */
static PN p5_in(Potion *P, int fd, const char *b, size_t n) { return p5_buf(fd, 0)->utf8 ? potion_str2(P, b, n) : p5_chars(P, b, n); }
/* the layers ":raw:utf8", ":encoding(UTF-8)", "<:bytes" ..: the last one that says anything about characters; -1 none does */
static int p5_layer(const char *l) {
  int u = -1;
  for (; (l = strchr(l, ':')); l++) {
    if (!strncasecmp(l, ":utf8", 5) || !strncasecmp(l, ":encoding(utf", 13)) u = 1;
    else if (!strncmp(l, ":raw", 4) || !strncmp(l, ":bytes", 6) || !strncmp(l, ":pop", 4)) u = 0;
  }
  return u;
}
/* a source file is bytes: outside of `use utf8` a byte >= 0x80 is the character of its value ("\303\251" is two characters). `use utf8`
 * counts from its line to the end of the block it is in, `no utf8` ends it. NULL when nothing changes */
static char *p5_src_chars(const char *s, long n, long *on) {
  long i, k = 0;
  int utf8 = 0, depth = 0, at = 0, bol = 1, hi = 0;
  char *o;
  for (i = 0; i < n && !hi; i++) hi = (unsigned char)s[i] >= 0x80;
  if (!hi) return NULL;
  o = malloc(2 * n + 1);
  if (!o) potion_allocation_error();
  for (i = 0; i < n; i++) {
    unsigned char c = (unsigned char)s[i];
    if (bol && c != ' ' && c != '\t' && c != '{' && c != ';') {
      bol = 0;
      if (i + 7 <= n && !strncmp(s + i, "no utf8", 7)) utf8 = 0;
      else if (!utf8 && ((i + 8 <= n && !strncmp(s + i, "use utf8", 8)) || (i + 18 <= n && (!strncmp(s + i, "use encoding 'utf8", 18) || !strncmp(s + i, "use encoding \"utf8", 18))))) { utf8 = 1; at = i == 0 || s[i - 1] == '\n' ? -1000000 : depth; } /* in column 0: the rest of the file (POD and strings have braces too) */
    }
    if (c == '\n' || c == ';' || c == '{') bol = 1;
    if (c == '{') depth++;
    else if (c == '}' && --depth < at && utf8) utf8 = 0;
    if (c < 0x80 || utf8) o[k++] = (char)c;
    else { o[k++] = (char)(0xC0 | c >> 6); o[k++] = (char)(0x80 | (c & 0x3F)); }
  }
  o[k] = 0;
  *on = k;
  return o;
}
static PN p5_srcchars(Potion *P, PN cl, PN self, PN code) { 
  long n;
  char *o = p5_src_chars(PN_STR_PTR(code), PN_STR_LEN(code), &n);
  PN r;
  if (!o) return code;
  r = potion_str2(P, o, n);
  free(o);
  return r;
}
static PN p5_charsn(Potion *P, PN cl, PN self, PN s) { return p5_chars(P, PN_STR_PTR(s), PN_STR_LEN(s)); } /* (the driver, for @ARGV) */
static int p5_deflayer[2]; /* use open: the layer of a handle opened for reading / writing */
static PN p5_useopen(Potion *P, PN cl, PN self, PN list) { /* use open LIST: the text of the list */
  const char *s = PN_STR_PTR(list);
  int u = p5_layer(s);
  if (u < 0) return PN_NIL;
  if (!strstr(s, "OUT") || strstr(s, "IN")) p5_deflayer[0] = u;
  if (!strstr(s, "IN") || strstr(s, "OUT")) p5_deflayer[1] = u;
  if (strstr(s, ":std")) { int i; for (i = 0; i < 3; i++) p5_buf(i, 0)->utf8 = u; }
  return PN_NIL;
}
/* the contents of the in-memory file at fd into its scalar (after every write and at close) */
static void p5_memsync(Potion *P, int fd) {
  PN ref;
  off_t pos, end;
  char *b;
  long n = 0;
  if (fd < 0 || fd >= P5_MEMFDS || (ref = p5_memrefs[fd]) == PN_NIL) return;
  pos = lseek(fd, 0, SEEK_CUR);
  end = lseek(fd, 0, SEEK_END);
  if (pos == -1 || end == -1) return;
  b = malloc(end + 1);
  if (!b) potion_allocation_error();
  lseek(fd, 0, SEEK_SET);
  while (n < end) {
    ssize_t r = read(fd, b + n, end - n);
    if (r == -1 && errno == EINTR) continue;
    if (r <= 0) break;
    n += r;
  }
  lseek(fd, pos, SEEK_SET);
  { PN v = p5_chars(P, b, n); potion_send(ref, PN_STR("p5assign"), v); }
  free(b);
}
/* open(FH, MODE, \$buf): an in-memory file. The contents live in an unlinked temporary file (like DATA), a handle
   for writing copies them back into the scalar (p5_memsync) */
static PN p5_memopen(Potion *P, int flags, PN ref) {
  struct PNFile *file;
  FILE *tmp = tmpfile();
  int fd;
  if (!tmp) { potion_define_global(P, PN_STR("$!"), PN_STR(strerror(errno))); return PN_NIL; }
  fd = dup(fileno(tmp));
  if (!(flags & O_TRUNC)) {
    PN s = p5_tostr(P, potion_send(ref, PN_STR("p5deref")));
    size_t sn, sw;
    char *o = p5_octets(P, s, &sn, NULL);
    sw = fwrite(o, 1, sn, tmp);
    free(o);
    if (sw != sn) { fclose(tmp); close(fd); return PN_NIL; }
    fflush(tmp);
  }
  fclose(tmp);
  lseek(fd, 0, (flags & O_APPEND) ? SEEK_END : SEEK_SET);
  p5_buf(fd, 1);
  if ((flags & (O_WRONLY | O_RDWR)) && fd < P5_MEMFDS) {
    p5_memrefs[fd] = ref;
    if (flags & O_TRUNC) potion_send(ref, PN_STR("p5assign"), PN_STR0);
  }
  file = (struct PNFile *)potion_object_new(P, PN_NIL, PN_VTABLE(PN_TFILE));
  file->fd = fd;
  file->path = PN_STR("SCALAR");
  PN_TOUCH(file);
  file->mode = flags;
  return (PN)file;
}

/**\memberof Lobby
  p5 3-arg open(FH, MODE, PATH): MODE is <, >, >>, +<, +>, +>> with an optional
  ":layer" suffix (ignored). On error sets $!.
  \return a new PNFile, or PN_NIL on error */
/* open(FH, "cmd|") / open(FH, "|cmd"): a pipe to `sh -c CMD`; the table maps the fd to its FILE and the child's pid,
   so that close waits for the child and open's value is the pid (perl). Windows: popen, the pid is unknown (0). */
static struct { int fd; FILE *fp; long pid; } p5_pipes[64];
#ifndef _WIN32
static FILE *p5_spawn_pipe(const char *cmd, int wr, long *pid) {
  int fds[2], j;
  pid_t c;
  if (pipe(fds) < 0) return NULL;
  if ((c = fork()) < 0) { int e = errno; close(fds[0]); close(fds[1]); errno = e; return NULL; }
  if (c == 0) { /* the child: its end of the pipe is stdin (|cmd) or stdout (cmd|); no other pipe ends stay open, as popen */
    for (j = 0; j < 64; j++) if (p5_pipes[j].fp) close(p5_pipes[j].fd);
    dup2(wr ? fds[0] : fds[1], wr ? 0 : 1);
    close(fds[0]); close(fds[1]);
    execl("/bin/sh", "sh", "-c", cmd, (char *)NULL);
    _exit(127);
  }
  close(wr ? fds[0] : fds[1]);
  *pid = (long)c;
  return fdopen(wr ? fds[1] : fds[0], wr ? "w" : "r");
}
#endif
static PN p5_popen(Potion *P, PN cmd, int wr) {
  FILE *fp;
  struct PNFile *file;
  long pid = 0;
  int i;
  p5_env_sync(P);
  fflush(stdout);
  cmd = p5_tostr(P, cmd);
#ifndef _WIN32
  fp = p5_spawn_pipe(p5_cstr(P, cmd), wr, &pid);
#else
  fp = popen(p5_cstr(P, cmd), wr ? "w" : "r");
#endif
  if (!fp) {
    potion_define_global(P, PN_STR("$!"), PN_STR(strerror(errno)));
    return PN_NIL;
  }
  for (i = 0; i < 64 && p5_pipes[i].fp; i++) ;
  if (i == 64) {
#ifndef _WIN32
    fclose(fp); waitpid((pid_t)pid, NULL, 0);
#else
    pclose(fp);
#endif
    return PN_NIL;
  }
  p5_pipes[i].fd = fileno(fp); p5_pipes[i].fp = fp; p5_pipes[i].pid = pid;
  p5_buf(p5_pipes[i].fd, 1);
  file = (struct PNFile *)potion_object_new(P, PN_NIL, PN_VTABLE(PN_TFILE));
  file->fd = p5_pipes[i].fd;
  file->path = cmd;
  PN_TOUCH(file);
  file->mode = wr ? O_WRONLY : O_RDONLY;
  return (PN)file;
}

/* the value of open(..): the child's pid for a command pipe (when known), else the handle (or undef on failure) */
static PN p5_openval(Potion *P, PN cl, PN self, PN h) {
  int i;
  if (PN_IS_PTR(h) && PN_TYPE(h) == PN_TFILE)
    for (i = 0; i < 64; i++)
      if (p5_pipes[i].fp && p5_pipes[i].fd == ((struct PNFile *)potion_fwd(h))->fd && p5_pipes[i].pid > 0)
        return PN_NUM(p5_pipes[i].pid);
  return h;
}

/* open(FH, ">&STDOUT"), open(FH, "<&", $fh), ">&=N":
   a duplicate of a handle, a standard handle name or a file descriptor */
static char p5_dup_badname[128]; /* the handle name p5_dupopen did not find ("" for a file descriptor) */
static PN p5_dupopen(Potion *P, int flags, PN target) {
  int fd = -1, nfd;
  struct PNFile *file;
  p5_dup_badname[0] = 0;
  if (PN_IS_PTR(target) && PN_VTYPE(target) == PN_TFILE) fd = ((struct PNFile *)target)->fd;
  else if (PN_IS_INT(target)) fd = (int)PN_INT(target);
  else {
    PN t = p5_tostr(P, target);
    const char *nm = PN_IS_STR(t) ? PN_STR_PTR(t) : "";
    if (*nm == '*') nm++;
    if (!strncmp(nm, "main::", 6)) nm += 6;
    if (!strcmp(nm, "STDIN")) fd = 0;
    else if (!strcmp(nm, "STDOUT")) fd = 1;
    else if (!strcmp(nm, "STDERR")) fd = 2;
    else if (*nm >= '0' && *nm <= '9') fd = atoi(nm);
    else {
      char gname[128];
      /* not named c: the potion_send macro has a local c that would capture it; the message must be an
       * interned string, potion_str_format gives one the method lookup does not find */
      snprintf(gname, sizeof gname, "*%s", nm);
      PN g = potion_send(P->lobby, potion_str(P, gname));
      if (PN_IS_PTR(g) && PN_VTYPE(g) == PN_TFILE)
        fd = ((struct PNFile *)g)->fd;
      else snprintf(p5_dup_badname, sizeof p5_dup_badname, "%s", nm);
    }
  }
  if (fd < 0 || (nfd = dup(fd)) < 0) {
    potion_define_global(P, PN_STR("$!"), PN_STR(strerror(fd < 0 ? EBADF : errno)));
    return PN_NIL;
  }
  p5_buf(nfd, 1);
  file = (struct PNFile *)potion_object_new(P, PN_NIL, PN_VTABLE(PN_TFILE));
  file->fd = nfd;
  file->path = PN_STR("dup");
  PN_TOUCH(file);
  file->mode = flags;
  return (PN)file;
}
/* pipe(READ, WRITE): the two ends as handles (the list (r, w)), the empty list on failure */
static PN p5_fdfile(Potion *P, int fd, int mode) {
  struct PNFile *file;
  p5_buf(fd, 1);
  file = (struct PNFile *)potion_object_new(P, PN_NIL, PN_VTABLE(PN_TFILE));
  file->fd = fd;
  file->path = PN_STR("pipe");
  PN_TOUCH(file);
  file->mode = mode;
  return (PN)file;
}
static PN p5_pipe_w = PN_NIL; /* the write end of the last p5pipe, taken by p5pipew */
static PN p5_pipe(Potion *P, PN cl, PN self) {
  int fds[2];
  static int rooted;
  if (!rooted) { potion_gc_root(P, &p5_pipe_w); rooted = 1; }
  p5_pipe_w = PN_NIL;
#ifdef _WIN32
  if (_pipe(fds, 65536, O_BINARY) != 0)
#else
  if (pipe(fds) != 0)
#endif
  { potion_define_global(P, PN_STR("$!"), PN_STR(strerror(errno))); return PN_NIL; }
  p5_pipe_w = p5_fdfile(P, fds[1], O_WRONLY);
  return p5_fdfile(P, fds[0], O_RDONLY);
}
static PN p5_pipew(Potion *P, PN cl, PN self) { PN w = p5_pipe_w; p5_pipe_w = PN_NIL; return w; }
static PN p5_open3a(Potion *P, PN cl, PN self, PN mode, PN path);
static PN p5_open3(Potion *P, PN cl, PN self, PN mode, PN path) {
  int l = p5_layer(PN_STR_PTR(mode)), wr = strchr(PN_STR_PTR(mode), '>') || !strncmp(PN_STR_PTR(mode), "|-", 2);
  PN h = p5_open3a(P, cl, self, mode, path);
  if (PN_IS_PTR(h) && PN_VTYPE(h) == PN_TFILE && ((struct PNFile *)h)->fd >= 0) {
    if (l < 0) l = p5_deflayer[wr];
    if (l > 0) p5_buf(((struct PNFile *)h)->fd, 0)->utf8 = 1;
  }
  return h;
}
static PN p5_open3a(Potion *P, PN cl, PN self, PN mode, PN path) {
  const char *m = PN_STR_PTR(mode);
  struct PNFile *file;
  int fd, flags;
  while (*m == ' ') m++;
  { /* dup modes: <& >& >>& +<& (and the fdopen forms with =) */
    const char *amp = strchr(m, '&');
    if (amp && amp > m && amp - m <= 3 && strspn(m, "+<>") == (size_t)(amp - m)) {
      int fl = !strncmp(m, "+<", 2) ? O_RDWR : !strncmp(m, ">>", 2) ?
        O_WRONLY | O_APPEND : *m == '>' ? O_WRONLY : O_RDONLY;
      PN r = p5_dupopen(P, fl, path);
      if (r == PN_NIL && p5_dup_badname[0]) { /* open($fh, "<&", NAME) of no handle: perl dies "Bad filehandle: NAME" */
        char eb[200];
        snprintf(eb, sizeof eb, "Bad filehandle: %s", p5_dup_badname);
        return potion_send(P->lobby, PN_STR("die"), potion_str(P, eb));
      }
      return r;
    }
  }
  if (!strncmp(m, "-|", 2)) return p5_popen(P, p5_tostr(P, path), 0); /* open(FH, "-|", CMD): read from a command */
  if (!strncmp(m, "|-", 2)) return p5_popen(P, p5_tostr(P, path), 1); /* open(FH, "|-", CMD): write to a command */
  if (!strncmp(m, "+<", 2)) flags = O_RDWR;
  else if (!strncmp(m, "+>>", 3)) flags = O_RDWR | O_CREAT | O_APPEND;
  else if (!strncmp(m, "+>", 2)) flags = O_RDWR | O_CREAT | O_TRUNC;
  else if (!strncmp(m, ">>", 2)) flags = O_WRONLY | O_CREAT | O_APPEND;
  else if (*m == '>') flags = O_WRONLY | O_CREAT | O_TRUNC;
  else if (*m == '<') flags = O_RDONLY;
  else return PN_NIL;
  if (p5_is_sref(P, path)) return p5_memopen(P, flags, path); /* open(FH, "<", \$buf): an in-memory file */
  path = p5_tostr(P, path);
  if (PN_IS_STR(path) && PN_STR_LEN(path) == 1 && PN_STR_PTR(path)[0] == '-') { /* open(FH, ">-") is STDOUT, "<-" is STDIN */
    if (flags == O_RDONLY) return p5_dupopen(P, flags, PN_NUM(0));
    if (flags == (O_WRONLY | O_CREAT | O_TRUNC) || flags == (O_WRONLY | O_CREAT | O_APPEND)) return p5_dupopen(P, flags, PN_NUM(1));
  }
  if ((fd = open(p5_cstr(P, path), flags | O_BINARY, 0666)) == -1) {
    potion_define_global(P, PN_STR("$!"), PN_STR(strerror(errno)));
    return PN_NIL;
  }
  p5_buf(fd, 1);
  file = (struct PNFile *)potion_object_new(P, PN_NIL, PN_VTABLE(PN_TFILE));
  file->fd = fd;
  file->path = path;
  PN_TOUCH(file);
  file->mode = flags;
  return (PN)file;
}

/**\memberof Lobby
  p5 2-arg open(FH, "<path"), ">path", ">>path", "path" (read).
  \return a new PNFile, or PN_NIL on error */
static PN p5_open2(Potion *P, PN cl, PN self, PN spec) {
  /* a copy of the text: the strings built below may move the GC string */
  char buf[1024], mb[8];
  const char *s = buf, *p;
  long n = 0;
  spec = p5_tostr(P, spec);
  snprintf(buf, sizeof buf, "%.*s", (int)PN_STR_LEN(spec), PN_STR_PTR(spec));
  while (*s == ' ') s++;
  { /* a trailing | reads from a command, a leading | writes to one */
    size_t l = strlen(s);
    while (l && s[l - 1] == ' ') l--;
    if (l > 1 && s[l - 1] == '|') {
      char cmd[1024];
      snprintf(cmd, sizeof cmd, "%.*s", (int)(l - 1), s); return p5_popen(P, PN_STR(cmd), 0);
    }
    if (s[0] == '|') {
      s++;
      while (*s == ' ') s++;
      return p5_popen(P, PN_STR(s), 1);
    }
  }
  while (s[n] == '+' || s[n] == '<' || s[n] == '>') n++;
  if (!n) return p5_open3(P, cl, self, PN_STR("<"), PN_STR(s));
  p = s + n;
  if (*p == '&') { /* dup of a handle: keep the & in the mode */
    char dm[8], tgt[512];
    int dl = (int)(n < 6 ? n : 6);
    p++;
    if (*p == '=') p++;
    while (*p == ' ') p++;
    snprintf(dm, sizeof dm, "%.*s&", dl, s);
    snprintf(tgt, sizeof tgt, "%s", p);
    { PN m = PN_STR(dm); return p5_open3(P, cl, self, m, PN_STR(tgt)); }
  }
  while (*p == ' ') p++;
  snprintf(mb, sizeof mb, "%.*s", (int)(n < 7 ? n : 7), s);
  { PN m = PN_STR(mb); return p5_open3(P, cl, self, m, PN_STR(p)); }
}

/* append another chunk to the read buffer of fd; 0 on eof or error */
static Potion *p5_fileP; /* for p5_fill: a read interrupted by alarm runs $SIG{ALRM} */
static int p5_fill_err; /* the last read of p5_fill failed (a directory): a slurp is undef, not "" */
static int p5_fill(struct PNFile *f) {
  char tmp[4096];
  struct p5buf *pb;
  ssize_t r;
  if (f->fd < 0) return 0;
  while ((r = read(f->fd, tmp, sizeof tmp)) == -1 && errno == EINTR) if (p5_fileP) p5_sig_dispatch(p5_fileP);
  p5_fill_err = r < 0;
  if (r < 0 && p5_fileP) { Potion *P = p5_fileP; int e = errno; potion_define_global(P, PN_STR("$!"), PN_STR(strerror(e))); errno = e; } /* <DIR>: EISDIR */
  if (r <= 0) return 0;
  pb = p5_buf(f->fd, 0);
  if (pb->pos == pb->len) pb->pos = pb->len = 0;
  pb->b = realloc(pb->b, pb->len + r);
  if (!pb->b) potion_allocation_error();
  memcpy(pb->b + pb->len, tmp, r);
  pb->len += r;
  return 1;
}

/* seek(FH, POS, WHENCE): the read buffer is dropped; tell(FH): the position of the next byte read */
static PN p5_seek(Potion *P, PN cl, PN self, PN pos, PN whence) {
  struct PNFile *f = (struct PNFile *)self;
  struct p5buf *pb;
  off_t r;
  int w = PN_IS_NUM(whence) ? (int)PN_DBL(whence) : 0;
  if (f->fd < 0) return PN_FALSE;
  pb = p5_buf(f->fd, 0);
  if (w == 1) { /* relative to the logical position, behind the buffered bytes */
    r = lseek(f->fd, (off_t)(PN_IS_NUM(pos) ? (long)PN_DBL(pos) : 0) - (pb->len - pb->pos), SEEK_CUR);
  } else
    r = lseek(f->fd, (off_t)(PN_IS_NUM(pos) ? (long)PN_DBL(pos) : 0), w == 2 ? SEEK_END : SEEK_SET);
  pb->pos = pb->len = 0;
  return r == (off_t)-1 ? PN_FALSE : PN_TRUE;
}
/* sysseek(FH, POS, WHENCE): the new position ("0 but true" for 0), undef at an error */
static PN p5_sysseek(Potion *P, PN cl, PN self, PN pos, PN whence) {
  struct PNFile *f = (struct PNFile *)self;
  off_t r;
  PN ok = p5_seek(P, cl, self, pos, whence); /* (PN_TEST evaluates its argument twice) */
  if (!PN_TEST(ok)) return PN_NIL;
  r = lseek(f->fd, 0, SEEK_CUR);
  return r == 0 ? PN_STR("0 but true") : PN_NUM((long)r);
}
static PN p5_tell(Potion *P, PN cl, PN self) {
  struct PNFile *f = (struct PNFile *)self;
  struct p5buf *pb;
  off_t r;
  if (f->fd < 0) return PN_NUM(-1);
  pb = p5_buf(f->fd, 0);
  r = lseek(f->fd, 0, SEEK_CUR);
  return r == (off_t)-1 ? PN_NUM(-1) : PN_NUM((long)r - (pb->len - pb->pos));
}

/* binmode(FH [, LAYER]): bytes, or characters with :utf8 / :encoding(UTF-8); true if FH is open. */
static PN p5_binmode(Potion *P, PN cl, PN self, PN layer) {
  struct PNFile *f = (struct PNFile *)self;
  if (f->fd >= 0) {
    PN l = layer == PN_NIL || layer == PN_P5NOARG ? PN_STR(":raw") : p5_tostr(P, layer);
    char t[200];
    int u;
    snprintf(t, sizeof t, ":%s", PN_STR_PTR(l)); /* binmode FH, "utf8" */
    if ((u = p5_layer(t)) >= 0) p5_buf(f->fd, 0)->utf8 = u;
  }
  return f->fd >= 0 ? PN_TRUE : PN_FALSE;
}

/* read(FH, $buf, LEN [, OFFSET]): the new value of $buf; the byte count is p5readn (undef at an error).
 * An OFFSET beyond the end pads with \0, a negative one counts from the end. */
static long p5_read_n = -1;
static PN p5_readbuf(Potion *P, PN cl, PN self, PN buf, PN len, PN off) {
  struct PNFile *f = (struct PNFile *)self;
  long want = PN_IS_NUM(len) ? (long)PN_DBL(len) : 0, o = PN_IS_NUM(off) ? (long)PN_DBL(off) : 0, have, got = 0, blen = 0, chars = 0;
  struct p5buf *pb;
  char *out, *old = NULL;
  PN r;
  p5_read_n = -1;
  if (want < 0) return potion_send(P->lobby, PN_STR("die"), PN_STR("Negative length"));
  if (f->fd < 0) return buf;
  if (PN_IS_STR(buf)) {
    blen = (long)PN_STR_LEN(buf);
    old = malloc(blen + 1);
    if (!old)
      potion_allocation_error();
    memcpy(old, PN_STR_PTR(buf), blen);
  }
  { /* OFFSET counts characters (a UTF-8 buffer): the byte position of character o, or the end plus NUL padding */
    long nch = 0, k, pad = 0;
    for (k = 0; k < blen; k++) if (((unsigned char)old[k] & 0xC0) != 0x80) nch++;
    if (o < 0) {
      if (-o > nch) { free(old); return potion_send(P->lobby, PN_STR("die"), PN_STR("Offset outside string")); }
      o += nch;
    }
    if (o > nch) { pad = o - nch; o = blen; }
    else { long c = 0; for (k = 0; k < blen && c < o; k++) if (((unsigned char)old[k] & 0xC0) != 0x80) { if (c == o) break; c++; }
           while (k < blen && ((unsigned char)old[k] & 0xC0) == 0x80) k++; o = c == 0 && o == 0 ? 0 : k; }
    pb = p5_buf(f->fd, 0);
    if (pb->utf8) { /* WANT characters */
      long c = 0, i = 0;
      for (;;) {
        long l;
        unsigned char b;
        if (pb->pos + i >= pb->len) { if (c >= want || !p5_fill(f)) break; pb = p5_buf(f->fd, 0); continue; }
        if (c >= want) break;
        b = (unsigned char)pb->b[pb->pos + i];
        l = b < 0xC0 ? 1 : b < 0xE0 ? 2 : b < 0xF0 ? 3 : 4;
        while (pb->pos + i + l > pb->len && p5_fill(f)) pb = p5_buf(f->fd, 0);
        if (pb->pos + i + l > pb->len) l = pb->len - pb->pos - i;
        i += l; c++;
      }
      got = i; chars = c;
    } else {
      while (pb->len - pb->pos < want && p5_fill(f)) pb = p5_buf(f->fd, 0);
      have = pb->len - pb->pos;
      chars = got = have < want ? have : want;
    }
    out = malloc(o + pad + 2 * got + 1);
    if (!out) potion_allocation_error();
    if (old) memcpy(out, old, o);
    memset(out + o, 0, pad);
    o += pad;
    { long i, k = o;
      for (i = 0; i < got; i++) {
        unsigned char c = (unsigned char)pb->b[pb->pos + i];
        if (c < 0x80 || pb->utf8 || PN_SYNTAX(P) != MODE_P2) out[k++] = (char)c;
        else { out[k++] = (char)(0xC0 | c >> 6); out[k++] = (char)(0x80 | (c & 0x3F)); }
      }
      pb->pos += got;
      o = k; }
  }
  p5_read_n = chars;
  r = potion_str2(P, out, o);
  free(out); free(old);
  return r;
}

static PN p5_readn(Potion *P, PN cl, PN self, PN assigned) {
  return p5_read_n < 0 ? PN_NIL : PN_NUM(p5_read_n);
}
/* syswrite(FH, SCALAR [, LENGTH [, OFFSET]]): write LENGTH bytes of SCALAR from OFFSET (a negative one counts
 * from the end) unbuffered; the byte count, undef at an error */
static PN p5_syswrite(Potion *P, PN cl, PN self, PN data, PN len, PN off) {
  struct PNFile *f = (struct PNFile *)self;
  size_t on;
  int wide;
  char *oct = p5_octets(P, data, &on, &wide);
  long blen = (long)on;
  long o = PN_IS_NUM(off) ? (long)PN_DBL(off) : 0, n = PN_IS_NUM(len) ? (long)PN_DBL(len) : blen, w;
  if (wide && PN_SYNTAX(P) == MODE_P2 && !p5_buf(f->fd >= 0 ? f->fd : 0, 0)->utf8) { free(oct); return potion_send(P->lobby, PN_STR("die"), PN_STR("Wide character in syswrite")); }
  if (n < 0) return potion_send(P->lobby, PN_STR("die"), PN_STR("Negative length"));
  if (o < 0) { if (-o > blen) return potion_send(P->lobby, PN_STR("die"), PN_STR("Offset outside string")); o += blen; }
  else if (o > blen) return potion_send(P->lobby, PN_STR("die"), PN_STR("Offset outside string"));
  if (n > blen - o) n = blen - o;
  if (f->fd < 0) { free(oct); return PN_NIL; }
  if (f->fd == 1) fflush(stdout); /* print is buffered: what was printed before comes first (perl with $| = 1) */
  else if (f->fd == 2) fflush(stderr);
  w = n ? (long)write(f->fd, oct + o, (size_t)n) : 0;
  free(oct);
  if (w < 0) { potion_define_global(P, PN_STR("$!"), PN_STR(strerror(errno))); return PN_NIL; }
  return PN_NUM(w);
}

/**\memberof PNFile
  p5 <FH>: the next line including its newline
  \return PNString or PN_NIL at eof */
static PN p5_readline1(Potion *P, PN cl, PN self) {
  struct PNFile *f = (struct PNFile *)self;
  long scan = 0, m = 1;
  char sepb[64] = "\n";
  int slurp = 0, para = 0;
  PN rs;
  if (f->fd < 0) return PN_NIL;
  rs = potion_send(P->lobby, potion_str(P, "$/")); /* $/ : the input record separator */
  if (p5_is_sref(P, rs)) { /* $/ = \N: records of N bytes, \0 reads the rest */
    PN nv = potion_send(rs, PN_STR("p5deref"));
    long want = PN_IS_INT(nv) ? PN_INT(nv) : PN_IS_DBL(nv) ? (long)PN_DBL(nv) : PN_IS_STR(nv) ? atol(PN_STR_PTR(nv)) : 0;
    struct p5buf *pb = p5_buf(f->fd, 0);
    if (want <= 0) rs = PN_NIL;
    else {
      while (pb->len - pb->pos < want && p5_fill(f)) pb = p5_buf(f->fd, 0);
      if (pb->len - pb->pos <= 0) return PN_NIL;
      { long n = pb->len - pb->pos < want ? pb->len - pb->pos : want;
        PN s = p5_in(P, f->fd, pb->b + pb->pos, n);
        pb = p5_buf(f->fd, 0);
        pb->pos += n;
        return s; }
    }
  }
  if (PN_IS_INT(rs) || PN_IS_DBL(rs)) rs = p5_tostr(P, rs); /* $/ = 3: the separator "3" */
  if (rs == PN_NIL) slurp = 1;
  else if (PN_IS_STR(rs)) {
    if (PN_STR_LEN(rs) == 0) { para = 1; strcpy(sepb, "\n\n"); m = 2; }
    else if (PN_STR_LEN(rs) < sizeof sepb) {
      if (p5_buf(f->fd, 0)->utf8) { memcpy(sepb, PN_STR_PTR(rs), PN_STR_LEN(rs)); m = PN_STR_LEN(rs); }
      else { size_t sn; char *so = p5_octets(P, rs, &sn, NULL); memcpy(sepb, so, sn); m = (long)sn; free(so); }
    }
  }
  for (;;) {
    struct p5buf *pb = p5_buf(f->fd, 0);
    char *nl = NULL;
    if (!slurp && pb->b && pb->len - pb->pos >= scan + m) {
      if (m == 1) nl = memchr(pb->b + pb->pos + scan, sepb[0], pb->len - pb->pos - scan);
      else {
        long i, end = pb->len - pb->pos - m;
        for (i = scan; i <= end; i++)
          if (!memcmp(pb->b + pb->pos + i, sepb, m)) { nl = pb->b + pb->pos + i; break; }
      }
    }
    if (nl) {
      long n = nl - (pb->b + pb->pos) + m;
      PN s = p5_in(P, f->fd, pb->b + pb->pos, n);
      pb = p5_buf(f->fd, 0);
      pb->pos += n;
      if (para) { /* extra blank lines after a paragraph are skipped */
        for (;;) {
          while (pb->pos < pb->len && pb->b[pb->pos] == '\n') pb->pos++;
          if (pb->pos < pb->len || !p5_fill(f)) break;
          pb = p5_buf(f->fd, 0);
        }
      }
      return s;
    }
    scan = pb->len - pb->pos > m ? pb->len - pb->pos - (m - 1) : 0;
    if (!p5_fill(f)) {
      pb = p5_buf(f->fd, 0);
      if (pb->len > pb->pos) {
        PN s = p5_in(P, f->fd, pb->b + pb->pos, pb->len - pb->pos);
        pb = p5_buf(f->fd, 0);
        pb->pos = pb->len;
        return s;
      }
      if (slurp && p5_buf(f->fd, 0)->lines == 0 && !p5_fill_err) return PN_STR(""); /* perl: the first slurp of a handle at its end is "", then undef */
      return PN_NIL;
    }
  }
}

/* handle => its name in ", <NAME> line N" of die/warn messages (open(TARGET, ..), p5_fh_label in the parser) */
static PN p5_fh_labels;
/**\memberof Lobby
  p5fhlabel(FH, NAME): the result of open, named NAME; FH */
static PN p5_fhlabel(Potion *P, PN cl, PN self, PN fh, PN name) {
  if (PN_IS_PTR(fh) && PN_VTYPE(fh) == PN_TFILE && PN_IS_STR(name)) potion_table_put(P, PN_NIL, p5_fh_labels, fh, name);
  return fh;
}
/* open($fh, ..) where $fh holds a name: the handle is the global *NAME (perl's symbolic file handle) */
static PN p5_symfh(Potion *P, PN cl, PN self, PN old, PN h) {
  if (PN_IS_STR(old) && PN_STR_LEN(old) > 0 && PN_IS_PTR(h) && PN_VTYPE(h) == PN_TFILE) {
    char gn[140];
    const char *nm = PN_STR_PTR(old);
    if (*nm == '*') nm++;
    if (!strncmp(nm, "main::", 6)) nm += 6;
    snprintf(gn, sizeof gn, "*%s", nm);
    potion_define_global(P, potion_str(P, gn), h);
    potion_table_put(P, PN_NIL, p5_fh_labels, h, potion_str(P, gn + 1));
  }
  return h;
}
/* a string used as a handle ($fh = 'TST'; <$fh>, eof($fh), close $fh, print $fh ..): the global handle *TST */
static PN p5_strfh(Potion *P, PN name) {
  char gn[140];
  const char *nm = PN_STR_PTR(name);
  PN g;
  if (PN_STR_LEN(name) == 0 || PN_STR_LEN(name) > 120) return PN_NIL;
  if (*nm == '*') nm++;
  if (!strncmp(nm, "main::", 6)) nm += 6;
  snprintf(gn, sizeof gn, "*%s", nm);
  g = potion_str(P, gn);
  if (potion_bind(P, P->lobby, g) == PN_NIL) return PN_NIL;
  g = potion_send(P->lobby, g);
  return PN_IS_PTR(g) && PN_VTYPE(g) == PN_TFILE ? g : PN_NIL;
}
static PN p5_str_readline(Potion *P, PN cl, PN self) { PN h = p5_strfh(P, self); return h == PN_NIL ? PN_NIL : potion_send(h, PN_STR("p5readline")); }
static PN p5_str_eof(Potion *P, PN cl, PN self) { PN h = p5_strfh(P, self); return h == PN_NIL ? PN_TRUE : potion_send(h, PN_STR("p5eof")); }
static PN p5_str_close(Potion *P, PN cl, PN self) { PN h = p5_strfh(P, self); return h == PN_NIL ? PN_FALSE : potion_send(h, PN_STR("p5close")); }
static PN p5_ebadf(Potion *P);
static PN p5_str_print(Potion *P, PN cl, PN self, PN str) { PN h = p5_strfh(P, self); return h == PN_NIL ? p5_ebadf(P) : potion_send(h, PN_STR("p5print"), str); }
static PN p5_str_say(Potion *P, PN cl, PN self, PN str) { PN h = p5_strfh(P, self); return h == PN_NIL ? p5_ebadf(P) : potion_send(h, PN_STR("p5say"), str); }
static PN p5_str_seek(Potion *P, PN cl, PN self, PN pos, PN wh) { PN h = p5_strfh(P, self); return h == PN_NIL ? PN_FALSE : potion_send(h, PN_STR("p5seek"), pos, wh); }
static PN p5_str_sysseek(Potion *P, PN cl, PN self, PN pos, PN wh) { PN h = p5_strfh(P, self); return h == PN_NIL ? PN_FALSE : potion_send(h, PN_STR("p5sysseek"), pos, wh); }
static PN p5_str_readall(Potion *P, PN cl, PN self) { PN h = p5_strfh(P, self); return h == PN_NIL ? PN_TUP0() : potion_send(h, PN_STR("p5readall")); }
static PN p5_str_binmode(Potion *P, PN cl, PN self, PN l) { PN h = p5_strfh(P, self); return h == PN_NIL ? p5_ebadf(P) : potion_send(h, PN_STR("p5binmode"), l); }
static PN p5_str_readbuf(Potion *P, PN cl, PN self, PN buf, PN len, PN off) {
  PN h = p5_strfh(P, self);
  if (h == PN_NIL) { p5_read_n = -1; p5_ebadf(P); return buf; }
  return potion_send(h, PN_STR("p5readbuf"), buf, len, off);
}
static PN p5_str_syswrite(Potion *P, PN cl, PN self, PN d, PN len, PN off) { PN h = p5_strfh(P, self); if (h == PN_NIL) { p5_ebadf(P); return PN_NIL; } return potion_send(h, PN_STR("p5syswrite"), d, len, off); }
static PN p5_str_tell(Potion *P, PN cl, PN self) { PN h = p5_strfh(P, self); return h == PN_NIL ? PN_NUM(-1) : potion_send(h, PN_STR("p5tell")); }
static PN p5_tell_nil(Potion *P, PN cl, PN self) { return PN_NUM(-1); }
/* print / say / binmode / read on an unopened handle: false, $! is EBADF */
static PN p5_ebadf(Potion *P) { potion_define_global(P, PN_STR("$!"), PN_STR(strerror(EBADF))); return PN_FALSE; }
static PN p5_print_nil(Potion *P, PN cl, PN self, PN str) { return p5_ebadf(P); }
static PN p5_binmode_nil(Potion *P, PN cl, PN self, PN layer) { return p5_ebadf(P); }
static PN p5_readbuf_nil(Potion *P, PN cl, PN self, PN buf, PN len, PN off) { p5_read_n = -1; p5_ebadf(P); return buf; }
static PN p5_symkeep(Potion *P, PN cl, PN self, PN old, PN h) {
  return PN_IS_STR(old) && PN_STR_LEN(old) > 0 ? old : h;
}
/* ", <NAME> line N" of the last handle read while its $. is not 0 (a die/warn message ends with it), else nil */
PN p5_lastfh_suffix(Potion *P) {
  PN fh = potion_send(P->lobby, PN_STR("*^LASTFH")), name;
  struct PNFile *f;
  long n;
  char buf[128];
  if (!(PN_IS_PTR(fh) && PN_VTYPE(fh) == PN_TFILE)) return PN_NIL;
  f = (struct PNFile *)fh;
  if (f->fd < 0 || f->fd >= p5nbufs || (n = p5bufs[f->fd].lines) <= 0) return PN_NIL;
  name = potion_table_at(P, PN_NIL, p5_fh_labels, fh);
  if (!PN_IS_STR(name)) {
    if (f->fd != 0) return PN_NIL;
    name = PN_STR("STDIN");
  }
  { PN rs = potion_send(P->lobby, PN_STR("$/")); /* perl says chunk when $/ is not "\n" */
    int chunk = !(PN_IS_STR(rs) && PN_STR_LEN(rs) == 1 && PN_STR_PTR(rs)[0] == '\n');
    snprintf(buf, sizeof buf, ", <%.*s> %s %ld", (int)(PN_STR_LEN(name) > 80 ? 80 : PN_STR_LEN(name)), PN_STR_PTR(name), chunk ? "chunk" : "line", n); }
  return potion_str(P, buf);
}

/* p5_readline1 and the line counter $. of that handle */
static long p5_argv_lines;
static PN p5_readline(Potion *P, PN cl, PN self) {
  PN line;
  potion_define_global(P, PN_STR("*^LASTFH"), self); /* bare eof tests the last handle read */
  line = p5_readline1(P, cl, self);
  if (line != PN_NIL) {
    struct PNFile *f = (struct PNFile *)self;
    long n = ++p5_buf(f->fd, 0)->lines;
    potion_define_global(P, PN_STR("$."), PN_NUM(n));
  }
  return line;
}

/**\memberof PNFile
  p5 eof(FH): true at end of file (or a closed handle) */
static PN p5_eof(Potion *P, PN cl, PN self) {
  struct PNFile *f = (struct PNFile *)self;
  struct p5buf *pb;
  if (f->fd < 0) return PN_TRUE;
  pb = p5_buf(f->fd, 0);
  if (pb->len > pb->pos) return PN_FALSE;
  return p5_fill(f) ? PN_FALSE : PN_TRUE;
}

/**\memberof Lobby
  p5 bare `eof` / `eof()`: the handle last read, true when none was */
static PN p5_eof_last(Potion *P, PN cl, PN self) {
  PN fh = potion_send(P->lobby, PN_STR("*^LASTFH"));
  if (!PN_IS_PTR(fh) || PN_VTYPE(fh) != PN_TFILE) return PN_TRUE;
  return p5_eof(P, cl, fh);
}

/**\memberof PNFile
  p5 print FH LIST: write the (already joined) string
  \return true, or false on a closed or failing handle */
static PN p5_write(Potion *P, PN self, PN str) {
  struct PNFile *f = (struct PNFile *)self;
  PN s = p5_tostr(P, str);
  size_t n;
  char *o = NULL;
  const char *p;
  long left;
  if (f->fd < 0) return PN_FALSE;
  if (p5_buf(f->fd, 0)->utf8 || !p5_hi(PN_STR_PTR(s), PN_STR_LEN(s))) { p = PN_STR_PTR(s); left = PN_STR_LEN(s); }
  else { p = o = p5_octets(P, s, &n, NULL); left = (long)n; }
  fflush(stdout); /* a duplicate of STDOUT writes to the same place: keep the order */
  while (left > 0) {
    ssize_t r = write(f->fd, p, left);
    if (r == -1) { if (errno == EINTR) continue; free(o); return PN_FALSE; }
    p += r; left -= r;
  }
  free(o);
  p5_memsync(P, f->fd); /* an in-memory file: its scalar sees the bytes at once */
  return PN_TRUE;
}
static PN p5_print(Potion *P, PN cl, PN self, PN str) {
  PN r = p5_write(P, self, str), ors;
  if (r != PN_TRUE) return r;
  ors = potion_send(P->lobby, potion_str(P, "$\\")); /* $\ : the output record separator */
  if (PN_IS_STR(ors) && PN_STR_LEN(ors)) r = p5_write(P, self, ors);
  return r;
}

/**\memberof PNFile
  p5 say FH LIST */
static PN p5_say(Potion *P, PN cl, PN self, PN str) {
  PN r = p5_write(P, self, str);
  if (r == PN_TRUE) r = p5_write(P, self, PN_STR("\n"));
  return r;
}

/**\memberof PNFile
  p5 close(FH)
  \return true, false if already closed */
static PN p5_close(Potion *P, PN cl, PN self) {
  struct PNFile *f = (struct PNFile *)self;
  int r;
  if (f->fd < 0) return PN_FALSE;
  p5_buf(f->fd, 1);
  { int i;
    for (i = 0; i < 64; i++)
      if (p5_pipes[i].fp && p5_pipes[i].fd == f->fd) {
        /* a command pipe: wait for the child, $? is its status */
        int st = -1;
#ifndef _WIN32
        fclose(p5_pipes[i].fp);
        while (waitpid((pid_t)p5_pipes[i].pid, &st, 0) < 0 && errno == EINTR) ;
#else
        st = pclose(p5_pipes[i].fp);
#endif
        p5_pipes[i].fp = NULL;
        f->fd = -1;
        potion_define_global(P, PN_STR("$?"), PN_NUM(st));
        return st == 0 ? PN_TRUE : PN_FALSE;
      } }
  while ((r = close(f->fd)) == -1 && errno == EINTR) ;
  f->fd = -1;
  return PN_TRUE;
}

/* select(FH): the default output handle of print/say without a handle (nil: STDOUT) */
static int p5_sel_on;
int p5_sel_out(Potion *P, const char *str, long len) {
  PN f;
  if (!p5_sel_on) return 0;
  f = potion_send(P->lobby, PN_STR("*P5::SELECTED"));
  if (!(PN_IS_PTR(f) && PN_VTYPE(f) == PN_TFILE)) return 0;
  p5_write(P, f, PN_STRN((char *)str, len));
  return 1;
}
/* $~ and $^ belong to a handle: select() keeps them of the handle it leaves and brings back those of the one
 * it selects. A handle is its bareword name (select(FH)), else its object; STDOUT is "STDOUT" */
static PN p5_sel_fmts = PN_NIL, p5_sel_key = PN_NIL;
static void p5_sel_switch(Potion *P, PN newkey) {
  PN t;
  if (p5_sel_fmts == PN_NIL) { potion_gc_root(P, &p5_sel_fmts); potion_gc_root(P, &p5_sel_key); p5_sel_fmts = potion_table_empty(P); }
  if (p5_sel_key == PN_NIL) p5_sel_key = PN_STR("STDOUT");
  if (newkey == p5_sel_key) return;
  t = PN_PUSH(PN_TUP(potion_send(P->lobby, PN_STR("$~"))), potion_send(P->lobby, PN_STR("$^")));
  potion_table_put(P, PN_NIL, p5_sel_fmts, p5_sel_key, t);
  t = potion_table_at(P, PN_NIL, p5_sel_fmts, newkey);
  potion_define_global(P, PN_STR("$~"), PN_IS_TUPLE(t) ? PN_TUPLE_AT(t, 0) : PN_NIL);
  potion_define_global(P, PN_STR("$^"), PN_IS_TUPLE(t) ? PN_TUPLE_AT(t, 1) : PN_NIL);
  p5_sel_key = newkey;
}
/* the $~ (top: $^) of the handle KEY: the globals for the selected one, else what select() kept */
PN p5_handle_fmt(Potion *P, PN key, int top) {
  PN t;
  if (p5_sel_key == PN_NIL || key == p5_sel_key || p5_sel_fmts == PN_NIL) return potion_send(P->lobby, PN_STR(top ? "$^" : "$~"));
  t = potion_table_at(P, PN_NIL, p5_sel_fmts, key);
  return PN_IS_TUPLE(t) ? PN_TUPLE_AT(t, top ? 1 : 0) : PN_NIL;
}
/* select(FH) returns the previously selected handle; select(undef, undef, undef, SECS) sleeps */
static PN p5_select(Potion *P, PN cl, PN self, PN fh, PN b, PN c, PN d) {
  PN prev = potion_send(P->lobby, PN_STR("*P5::SELECTED"));
  { PN nm = potion_send(P->lobby, PN_STR("$P5::SELNAME_NEXT")); /* the name of a bareword handle (p5fhname), for write */
    if (PN_IS_STR(nm) || (fh != PN_P5NOARG && fh != PN_NIL && !PN_IS_INT(d) && !PN_IS_DBL(d))) { /* a nil handle may arrive as the missing-argument sentinel */
      PN fn = PN_IS_PTR(fh) && PN_VTYPE(fh) == PN_TFILE ? p5_fh_name_of(P, fh) : PN_NIL;
      PN key = PN_IS_STR(nm) ? potion_str(P, PN_STR_PTR(nm)) : PN_IS_STR(fn) ? potion_str(P, PN_STR_PTR(fn))
             : (PN_IS_PTR(fh) && PN_VTYPE(fh) == PN_TFILE && ((struct PNFile *)fh)->fd != 1) ? fh : PN_STR("STDOUT");
      if (PN_IS_STR(key) && (!strcmp(PN_STR_PTR(key), "main::STDOUT") || !strcmp(PN_STR_PTR(key), "STDOUT"))) key = PN_STR("STDOUT");
      p5_sel_switch(P, key);
      potion_define_global(P, PN_STR("$P5::SELNAME"), PN_IS_STR(nm) ? nm : PN_NIL);
      potion_define_global(P, PN_STR("$P5::SELNAME_NEXT"), PN_NIL);
    } }
  if (d == PN_P5NOARG) d = PN_NIL; /* call sites are padded with the missing-argument sentinel */
  if (b == PN_P5NOARG) b = PN_NIL;
  if (PN_IS_INT(d) || PN_IS_DBL(d)) {
    double secs = PN_IS_INT(d) ? (double)PN_INT(d) : PN_DBL(d);
    if (secs > 0) usleep((useconds_t)(secs * 1e6));
    return PN_ZERO;
  }
  if (PN_IS_PTR(fh) && PN_VTYPE(fh) == PN_TFILE) {
    struct PNFile *f = (struct PNFile *)fh;
    p5_sel_on = !(f->fd == 1);
    potion_define_global(P, PN_STR("*P5::SELECTED"), p5_sel_on ? fh : PN_NIL);
  } else if (fh != PN_NIL) {
    p5_sel_on = 0;
    potion_define_global(P, PN_STR("*P5::SELECTED"), PN_NIL);
  }
  return PN_IS_PTR(prev) ? prev : PN_STR("main::STDOUT"); /* perl: the name of a bareword handle */
}

/* $^I in-place edit: the backup name of PATH for the extension EXT ("bak.*" is a prefix, '*' the
 * basename; without '*' the extension is appended) */
static PN p5_inplace_backup(Potion *P, PN path, PN ext) {
  const char *p = PN_STR_PTR(path), *e = PN_STR_PTR(ext), *base = strrchr(p, '/');
  long dirlen = base ? (long)(base - p) + 1 : 0, n = 0, i;
  char *b = malloc(PN_STR_LEN(path) + PN_STR_LEN(ext) * (PN_STR_LEN(path) + 1) + 2);
  PN r;
  if (!b) potion_allocation_error();
  base = base ? base + 1 : p;
  if (!strchr(e, '*')) {
    memcpy(b, p, PN_STR_LEN(path));
    memcpy(b + PN_STR_LEN(path), e, PN_STR_LEN(ext));
    n = PN_STR_LEN(path) + PN_STR_LEN(ext);
  }
  else {
    int slash = strchr(e, '/') != NULL;
    if (!slash) { memcpy(b, p, dirlen); n = dirlen; }
    for (i = 0; i < (long)PN_STR_LEN(ext); i++) {
      if (e[i] == '*') {
        memcpy(b + n, base, strlen(base));
        n += strlen(base);
      }
      else b[n++] = e[i];
    }
  }
  r = PN_STRN(b, n);
  free(b);
  return r;
}
/* the end of an in-place edited file: close ARGVOUT, print goes to STDOUT again */
static void p5_inplace_end(Potion *P) {
  PN out = potion_send(P->lobby, PN_STR("*ARGVOUT"));
  if (PN_IS_PTR(out) && PN_VTYPE(out) == PN_TFILE) {
    struct PNFile *f = (struct PNFile *)out;
    if (f->fd >= 0) { close(f->fd); f->fd = -1; }
    potion_define_global(P, PN_STR("*ARGVOUT"), PN_NIL);
    potion_define_global(P, PN_STR("*P5::SELECTED"), PN_NIL);
    p5_sel_on = 0;
  }
}
/* start the in-place edit of the file just opened for reading: move it to the backup (or unlink
 * it), create it again as ARGVOUT and select that */
static void p5_inplace_begin(Potion *P, PN path, PN ext) {
  struct stat st;
  PN out;
  mode_t mode = 0666;
  if (stat(p5_cstr(P, path), &st) == 0) mode = st.st_mode & 07777;
  if (PN_STR_LEN(ext)) {
    PN bak = p5_inplace_backup(P, path, ext);
    if (!strcmp(p5_cstr(P, path), p5_cstr(P, bak)) || rename(p5_cstr(P, path), p5_cstr(P, bak)) != 0) unlink(p5_cstr(P, path)); /* $^I = '*': the backup is the file itself */
  } else unlink(p5_cstr(P, path));
  out = p5_open3(P, PN_NIL, PN_NIL, PN_STR(">"), path);
  if (out == PN_NIL || out == PN_FALSE) return;
  chmod(p5_cstr(P, path), mode);
  potion_define_global(P, PN_STR("*ARGVOUT"), out);
  potion_define_global(P, PN_STR("*P5::SELECTED"), out);
  p5_sel_on = 1;
}

/* open the next file of @ARGV (shifted off) as *ARGV: the handle, or false when it cannot be opened (warned) */
static PN p5_argv_next(Potion *P, PN cl, PN self, PN argv) {
  PN path = potion_tuple_shift(P, cl, argv);
  PN file = p5_open3(P, cl, self, PN_STR("<"), path);
  if (file == PN_NIL) {
    /* perl warns on an unopenable @ARGV file and moves on to the next */
    PN err = potion_send(P->lobby, PN_STR("$!"));
    path = p5_tostr(P, path);
    fprintf(stderr, "Can't open %s: %s\n",
            PN_IS_STR(path) ? PN_STR_PTR(path) : "?",
            PN_IS_STR(err) ? PN_STR_PTR(err) : "unknown");
    return PN_FALSE;
  }
  potion_define_global(P, PN_STR("*ARGV"), file);
  potion_define_global(P, PN_STR("$ARGV"), ((struct PNFile *)file)->path);
  { PN ext = potion_send(P->lobby, PN_STR("$^I")); /* in-place edit */
    if (PN_IS_STR(ext)) p5_inplace_begin(P, path, ext); }
  return file;
}
/* a new @ARGV list for <> / eof(): forget the handle of the old one */
static PN p5_argv_start(Potion *P, PN cl, PN active, PN file, PN input, PN argv) {
  if (active == PN_NIL && PN_IS_PTR(file) && PN_VTYPE(file) == PN_TFILE) { /* *ARGV = *DATA: the first <> reads that handle */
    potion_define_global(P, PN_STR("$P5::ARGV_LIST"), argv);
    return file;
  }
  if (PN_IS_PTR(file) && PN_VTYPE(file) == PN_TFILE && file != input)
    p5_close(P, cl, file);
  potion_define_global(P, PN_STR("*ARGV"), PN_NIL);
  potion_define_global(P, PN_STR("$P5::ARGV_LIST"), argv);
  p5_argv_lines = 0;
  return PN_NIL;
}

/**\memberof Lobby
  p5 diamond operator: read the next record from @ARGV files, or STDIN when
  @ARGV is empty before the first read. Files are consumed from @ARGV.
*/
static PN p5_argv_read(Potion *P, PN cl, PN self, PN argv) {
  PN active = potion_send(P->lobby, PN_STR("$P5::ARGV_LIST"));
  PN file = potion_send(P->lobby, PN_STR("*ARGV"));
  PN input = potion_send(P->lobby, PN_STR("*STDIN"));
  if (!PN_IS_TUPLE(argv)) argv = PN_TUP0();
  if (active != argv || file == PN_FALSE) file = p5_argv_start(P, cl, active, file, input, argv); /* a <> after the end starts over: @ARGV or STDIN */
  for (;;) {
    if (PN_IS_PTR(file) && PN_VTYPE(file) == PN_TFILE) {
      PN line = p5_readline(P, cl, file);
      if (line != PN_NIL) { potion_define_global(P, PN_STR("$."), PN_NUM(++p5_argv_lines)); return line; } /* $. runs on over all the files */
      if (file != input) p5_close(P, cl, file);
      p5_inplace_end(P);
      potion_define_global(P, PN_STR("*ARGV"), PN_FALSE);
      file = PN_FALSE;
    }
    if (PN_TUPLE_LEN(argv) > 0) { file = p5_argv_next(P, cl, self, argv); continue; }
    if (file == PN_NIL) {
      PN ext = potion_send(P->lobby, PN_STR("$^I"));
      if (PN_IS_STR(ext)) fputs("-i used with no filenames on the command line, reading from STDIN.\n", stderr);
      file = input;
      potion_define_global(P, PN_STR("*ARGV"), file);
      continue;
    }
    return PN_NIL;
  }
}

/**\memberof Lobby
  p5 `eof()`: the end of the last file of <>. The current file not at its end is false; else the next
  files of @ARGV are opened (as <> does) until one has data; with nothing read yet and an empty @ARGV it is STDIN */
static PN p5_argv_eof(Potion *P, PN cl, PN self, PN argv) {
  PN active = potion_send(P->lobby, PN_STR("$P5::ARGV_LIST"));
  PN file = potion_send(P->lobby, PN_STR("*ARGV"));
  PN input = potion_send(P->lobby, PN_STR("*STDIN"));
  if (!PN_IS_TUPLE(argv)) argv = PN_TUP0();
  if (PN_IS_PTR(file) && PN_VTYPE(file) == PN_TFILE && p5_eof(P, cl, file) == PN_FALSE) return PN_FALSE;
  if (active != argv || file == PN_FALSE) file = p5_argv_start(P, cl, active, file, input, argv);
  for (;;) {
    if (PN_IS_PTR(file) && PN_VTYPE(file) == PN_TFILE) {
      if (p5_eof(P, cl, file) == PN_FALSE) return PN_FALSE;
      if (PN_TUPLE_LEN(argv) == 0) return PN_TRUE; /* the last file stays *ARGV: the next <> ends there, it does not start over */
      if (file != input) p5_close(P, cl, file);
      p5_inplace_end(P);
      potion_define_global(P, PN_STR("*ARGV"), PN_FALSE);
      file = PN_FALSE;
    }
    if (PN_TUPLE_LEN(argv) > 0) { file = p5_argv_next(P, cl, self, argv); continue; }
    if (file == PN_NIL) {
      file = input;
      potion_define_global(P, PN_STR("*ARGV"), file);
      continue;
    }
    return PN_TRUE;
  }
}

/* <> / <FH> in list context: all remaining records */
static PN p5_argv_all(Potion *P, PN cl, PN self, PN argv) {
  PN out = PN_TUP0(), line;
  while ((line = p5_argv_read(P, cl, self, argv)) != PN_NIL) out = PN_PUSH(out, line);
  return out;
}
static PN p5_read_all(Potion *P, PN cl, PN self) {
  PN out = PN_TUP0(), line;
  while ((line = p5_readline(P, cl, self)) != PN_NIL) out = PN_PUSH(out, line);
  return out;
}

/* the bareword handle STDIN: fd 0 */
static void p5_std_in(Potion *P) {
  struct PNFile *file = (struct PNFile *)potion_object_new(P, PN_NIL, PN_VTABLE(PN_TFILE));
  file->fd = 0;
  file->path = PN_STR("STDIN");
  PN_TOUCH(file);
  file->mode = O_RDONLY;
  potion_define_global(P, PN_STR("*STDIN"), (PN)file);
  { /* STDOUT and STDERR as handle values: \*STDOUT, open(FH, ">&", \*STDERR); print STDOUT / STDERR LIST keep their own paths */
    static const char *const nm[2] = { "STDOUT", "STDERR" };
    int i;
    for (i = 0; i < 2; i++) {
      struct PNFile *f = (struct PNFile *)potion_object_new(P, PN_NIL, PN_VTABLE(PN_TFILE));
      f->fd = i + 1;
      f->path = PN_STR(nm[i]);
      PN_TOUCH(f);
      f->mode = O_WRONLY;
      potion_define_global(P, PN_STR(i ? "*STDERR" : "*STDOUT"), (PN)f);
    }
  }
}

/**\memberof Lobby
  the text after __END__/__DATA__ becomes the handle DATA: an unlinked temporary file
  \return the new PNFile */
static PN p5_data(Potion *P, PN cl, PN self, PN text) {
  struct PNFile *file;
  FILE *tmp = tmpfile();
  int fd, wide;
  if (!tmp) return PN_NIL;
  fd = dup(fileno(tmp));
  { size_t tn, tw;
    char *o = p5_octets(P, text, &tn, &wide);
    tw = fwrite(o, 1, tn, tmp);
    free(o);
    if (tw != tn) { fclose(tmp); return PN_NIL; } }
  fflush(tmp);
  lseek(fd, 0, SEEK_SET);
  fclose(tmp);
  p5_buf(fd, 1)->utf8 = wide; /* a source with use utf8 */
  file = (struct PNFile *)potion_object_new(P, PN_NIL, PN_VTABLE(PN_TFILE));
  file->fd = fd;
  file->path = PN_STR("DATA");
  PN_TOUCH(file);
  file->mode = O_RDONLY;
  potion_define_global(P, PN_STR("*DATA"), (PN)file);
  { /* `*ARGV = *DATA` ran in a BEGIN block, before the handle existed */
    PN alias = potion_bind(P, P->lobby, PN_STR("$P5::DATA_ALIAS")) == PN_NIL ? PN_NIL : potion_send(P->lobby, PN_STR("$P5::DATA_ALIAS"));
    if (PN_IS_STR(alias)) potion_define_global(P, PN_STRCAT("*", PN_STR_PTR(alias)), (PN)file);
  }
  return (PN)file;
}

/* -e -f -d -r -w -x -o -R -W -X -O -z -s -l -p -S -b -c -u -g -k -t -T -B -M -A -C FILE: FILE is a path or an open handle,
 * "_" is the file of the last test. Undef when the file does not exist, "" for false. */
static time_t p5_basetime;
static int p5_ft_lstat; /* the last stat of a filetest was the lstat of -l: -l _ needs that */
static char lastpath[1024]; /* the file of the last stat / file test: the file of "_" */
static PN p5_ftest(Potion *P, PN cl, PN self, PN op, PN arg) {
  static struct stat st;
  int o = PN_STR_PTR(op)[0], ok;
  const char *path = NULL;
  PN sv = PN_NIL;
  { PN bt = potion_bind(P, P->lobby, PN_STR("$^T")) == PN_NIL ? PN_NIL : potion_send(P->lobby, PN_STR("$^T")); /* -M -A -C count from $^T, the program start */
    p5_basetime = PN_IS_INT(bt) ? (time_t)PN_INT(bt) : PN_IS_DBL(bt) ? (time_t)PN_DBL(bt) : time(NULL); }
  { /* use overload -X => sub { ($obj, "r") }; a stacked -r -w $obj (arg "_") asks the same object again */
    static PN lastobj;
    static int rooted;
    PN m = PN_NIL;
    if (!rooted) { rooted = 1; potion_gc_root(P, &lastobj); }
    if (lastobj != PN_NIL && PN_IS_STR(arg) && PN_STR_LEN(arg) == 1 && PN_STR_PTR(arg)[0] == '_') arg = lastobj;
    lastobj = PN_NIL;
    if (PN_IS_PTR(arg) && PN_VTYPE(arg) != PN_TFILE && !PN_IS_STR(arg)) m = p5_overload_find(P, arg, "-X");
    if (m != PN_NIL) {
      char oc = (char)o;
      PN r = potion_send(m, PN_STR("p5callv"), PN_PUSH(PN_PUSH(PN_TUP(arg), PN_STRN(&oc, 1)), PN_NIL));
      lastobj = arg;
      return r;
    }
  }
  if (PN_IS_STR(arg) && PN_STR_LEN(arg) > 0 && PN_STR_LEN(arg) < 120 && isupper((unsigned char)PN_STR_PTR(arg)[0])) { /* -T FH: a bareword handle */
    struct stat st2;
    char nb[128];
    memcpy(nb, PN_STR_PTR(arg), PN_STR_LEN(arg)); nb[PN_STR_LEN(arg)] = 0;
    if (stat(nb, &st2) != 0) { PN h = p5_strfh(P, arg); if (h != PN_NIL) arg = h; }
  }
  if (PN_IS_PTR(arg) && PN_VTYPE(arg) == PN_TFILE) {
    struct PNFile *f = (struct PNFile *)arg;
    if (o == 't') return isatty(f->fd) ? PN_NUM(1) : PN_STR0;
    if ((o == 'T' || o == 'B') && f->fd >= 0) { /* the data of the handle from its position: buffered, else the next bytes of the fd */
      unsigned char buf[512];
      long n = 0, i, odd = 0;
      if (f->fd < p5nbufs && p5bufs[f->fd].pos < p5bufs[f->fd].len) {
        n = p5bufs[f->fd].len - p5bufs[f->fd].pos; if (n > (long)sizeof buf) n = sizeof buf;
        memcpy(buf, p5bufs[f->fd].b + p5bufs[f->fd].pos, n);
      } else {
        off_t at = lseek(f->fd, 0, SEEK_CUR);
        if (at != (off_t)-1) { ssize_t r = read(f->fd, buf, sizeof buf); n = r > 0 ? r : 0; lseek(f->fd, at, SEEK_SET); }
      }
      if (n == 0) return PN_NUM(1); /* at EOF both are true (perlfunc) */
      for (i = 0; i < n; i++) {
        if (buf[i] == 0) { odd = n; break; }
        if (buf[i] < 32 && buf[i] != '\n' && buf[i] != '\r' && buf[i] != '\t' && buf[i] != '\b' && buf[i] != '\f' && buf[i] != 27) odd++;
      }
      return (o == 'T') == (odd * 3 < n) ? PN_NUM(1) : PN_STR0;
    }
    ok = fstat(f->fd, &st) == 0;
    if (ok && PN_IS_STR(f->path)) { strncpy(lastpath, PN_STR_PTR(f->path), sizeof lastpath - 1); path = lastpath; }
  } else {
    sv = p5_tostr(P, arg);
    if (PN_STR_LEN(sv) == 1 && PN_STR_PTR(sv)[0] == '_') {
      if (o == 'l' && !p5_ft_lstat) return potion_send(P->lobby, PN_STR("die"), PN_STR("The stat preceding -l _ wasn't an lstat"));
      ok = lastpath[0] != 0; path = lastpath; if (ok) ok = (o == 'l' ? lstat(path, &st) : stat(path, &st)) == 0;
    } else {
      path = p5_cstr(P, sv);
      p5_ft_lstat = o == 'l';
      ok = (o == 'l' ? lstat(path, &st) : stat(path, &st)) == 0;
      strncpy(lastpath, path, sizeof lastpath - 1);
      path = lastpath;
    }
  }
  if (o == 't') return PN_STR0;
  if (!ok) { return PN_NIL; }
  switch (o) {
  case 'e': return PN_NUM(1);
  case 'f': return S_ISREG(st.st_mode) ? PN_NUM(1) : PN_STR0;
  case 'd': return S_ISDIR(st.st_mode) ? PN_NUM(1) : PN_STR0;
  case 'l': return S_ISLNK(st.st_mode) ? PN_NUM(1) : PN_STR0;
  case 'p': return S_ISFIFO(st.st_mode) ? PN_NUM(1) : PN_STR0;
  case 'S': return S_ISSOCK(st.st_mode) ? PN_NUM(1) : PN_STR0;
  case 'b': return S_ISBLK(st.st_mode) ? PN_NUM(1) : PN_STR0;
  case 'c': return S_ISCHR(st.st_mode) ? PN_NUM(1) : PN_STR0;
  case 'u': return st.st_mode & S_ISUID ? PN_NUM(1) : PN_STR0;
  case 'g': return st.st_mode & S_ISGID ? PN_NUM(1) : PN_STR0;
  case 'k': return st.st_mode & S_ISVTX ? PN_NUM(1) : PN_STR0;
  case 'z': return st.st_size == 0 ? PN_NUM(1) : PN_STR0;
  case 's': return PN_NUM((long)st.st_size); /* 0 for an empty file (false, but defined: perl 5.42) */
  case 'o': case 'O': return st.st_uid == geteuid() ? PN_NUM(1) : PN_STR0;
  case 'r': case 'R': return path && access(path, R_OK) == 0 ? PN_NUM(1) : PN_STR0;
  case 'w': case 'W': return path && access(path, W_OK) == 0 ? PN_NUM(1) : PN_STR0;
  case 'x': case 'X': return path && access(path, X_OK) == 0 ? PN_NUM(1) : PN_STR0;
  case 'M': return potion_double(P, (double)(p5_basetime - st.st_mtime) / 86400.0);
  case 'A': return potion_double(P, (double)(p5_basetime - st.st_atime) / 86400.0);
  case 'C': return potion_double(P, (double)(p5_basetime - st.st_ctime) / 86400.0);
  case 'T': case 'B': {
    unsigned char buf[512];
    FILE *fp = path ? fopen(path, "rb") : NULL;
    size_t n, i, odd = 0;
    if (!fp) return PN_STR0;
    n = fread(buf, 1, sizeof buf, fp);
    fclose(fp);
    if (n == 0) return PN_NUM(1); /* an empty file is both */
    for (i = 0; i < n; i++) {
      if (buf[i] == 0) { odd = n; break; }
      if (buf[i] < 32 && buf[i] != '\n' && buf[i] != '\r' && buf[i] != '\t' && buf[i] != '\b' && buf[i] != '\f' && buf[i] != 27) odd++;
    }
    return (o == 'T') == (odd * 3 < n) ? PN_NUM(1) : PN_STR0;
  }
  }
  return PN_STR0;
}

/* ---- file system operations: chmod chown utime mkdir rmdir chdir rename link symlink readlink truncate stat lstat
 * opendir readdir closedir rewinddir. They return the perl values (true/false, counts, lists); a failure sets $! to
 * the error text. A file argument is a path or an open handle (fchmod/fchown/futimes/fstat/ftruncate). */
static PN p5_oserr(Potion *P) {
  potion_define_global(P, PN_STR("$!"), PN_STR(strerror(errno)));
  return PN_FALSE;
}
static int p5_isfh(PN a) { return PN_IS_PTR(a) && PN_VTYPE(a) == PN_TFILE && ((struct PNFile *)a)->fd >= 0; }
#define p5_cpath(P, a) p5_cstr(P, a)

static PN p5_mkdir(Potion *P, PN cl, PN self, PN path, PN mode) {
  long m = PN_IS_INT(mode) ? PN_INT(mode) : 0777;
#ifdef _WIN32
  if (mkdir(p5_cpath(P, path)) == 0) return PN_NUM(1);
  (void)m;
#else
  if (mkdir(p5_cpath(P, path), (mode_t)m) == 0) return PN_NUM(1);
#endif
  return p5_oserr(P);
}
static PN p5_rmdir(Potion *P, PN cl, PN self, PN path) { return rmdir(p5_cpath(P, path)) == 0 ? PN_NUM(1) : p5_oserr(P); }
static PN p5_chdir(Potion *P, PN cl, PN self, PN path) {
  if (PN_IS_PTR(path) && PN_VTYPE(path) == PN_TFILE) return potion_send(P->lobby, PN_STR("die"), PN_STR("The fchdir function is unimplemented"));
  if (path == PN_P5NOARG) { errno = EINVAL; return p5_oserr(P); } /* chdir() without $ENV{HOME} and $ENV{LOGDIR} */
  return chdir(p5_cpath(P, path)) == 0 ? PN_NUM(1) : p5_oserr(P);
}
/* the directory of chdir(): $ENV{HOME}, else $ENV{LOGDIR}; without both PN_P5NOARG (chdir fails with EINVAL) */
static PN p5_homedir(Potion *P, PN cl, PN self) {
  const char *h;
  p5_env_sync(P);
  h = getenv("HOME");
  if (!h || !*h) h = getenv("LOGDIR");
  return h && *h ? PN_STR(h) : PN_P5NOARG;
}
static PN p5_rename(Potion *P, PN cl, PN self, PN a, PN b) {
  char from[1024];
  snprintf(from, sizeof from, "%s", p5_cpath(P, a));
  return rename(from, p5_cpath(P, b)) == 0 ? PN_NUM(1) : p5_oserr(P);
}
static PN p5_link(Potion *P, PN cl, PN self, PN a, PN b) {
#ifdef _WIN32
  errno = ENOSYS; return p5_oserr(P);
#else
  char from[1024];
  snprintf(from, sizeof from, "%s", p5_cpath(P, a));
  return link(from, p5_cpath(P, b)) == 0 ? PN_NUM(1) : p5_oserr(P);
#endif
}
static PN p5_symlink(Potion *P, PN cl, PN self, PN a, PN b) {
#ifdef _WIN32
  errno = ENOSYS; return p5_oserr(P);
#else
  char from[1024];
  snprintf(from, sizeof from, "%s", p5_cpath(P, a));
  return symlink(from, p5_cpath(P, b)) == 0 ? PN_NUM(1) : p5_oserr(P);
#endif
}
static PN p5_readlink(Potion *P, PN cl, PN self, PN path) {
#ifdef _WIN32
  return PN_NIL;
#else
  char buf[4096];
  ssize_t n = readlink(p5_cpath(P, path), buf, sizeof buf - 1);
  if (n < 0) { p5_oserr(P); return PN_NIL; }
  return p5_chars(P, buf, (size_t)n);
#endif
}
/* Cwd: the working directory, and a path with symlinks, . and .. resolved (undef and $! when it does not exist) */
/* POSIX: uname strerror dup dup2 close _exit */
static PN p5_uname(Potion *P, PN cl, PN self, PN x) {
  PN r = PN_TUP0();
#ifdef _WIN32
  r = PN_PUSH(r, PN_STR("Windows NT")); r = PN_PUSH(r, PN_STR("")); r = PN_PUSH(r, PN_STR("")); r = PN_PUSH(r, PN_STR("")); r = PN_PUSH(r, PN_STR("x86_64"));
#else
  struct utsname u;
  if (uname(&u) < 0) return r;
  r = PN_PUSH(r, PN_STR(u.sysname)); r = PN_PUSH(r, PN_STR(u.nodename)); r = PN_PUSH(r, PN_STR(u.release));
  r = PN_PUSH(r, PN_STR(u.version)); r = PN_PUSH(r, PN_STR(u.machine));
#endif
  return r;
}
static PN p5_strerror(Potion *P, PN cl, PN self, PN n) { return PN_STR(strerror((int)p5_ival(P, n))); }
static PN p5_posixret(Potion *P, int r) { /* perl: "0 but true", undef after an error */
  if (r < 0) { potion_define_global(P, PN_STR("$!"), PN_STR(strerror(errno))); return PN_NIL; }
  return r == 0 ? PN_STR("0 but true") : PN_NUM(r);
}
static PN p5_dup(Potion *P, PN cl, PN self, PN fd, PN to) { return p5_posixret(P, p5_ival(P, to) < 0 ? dup((int)p5_ival(P, fd)) : dup2((int)p5_ival(P, fd), (int)p5_ival(P, to))); }
static PN p5_fdclose(Potion *P, PN cl, PN self, PN fd) { return p5_posixret(P, close((int)p5_ival(P, fd))); }
static PN p5_fastexit(Potion *P, PN cl, PN self, PN n) { _exit((int)p5_ival(P, n)); return PN_NIL; }
static PN p5_getcwd(Potion *P, PN cl, PN self, PN x) {
  char buf[4096];
  if (!getcwd(buf, sizeof buf)) { p5_oserr(P); return PN_NIL; }
#ifdef _WIN32
  for (char *s = buf; *s; s++) if (*s == '\\') *s = '/';
#endif
  return p5_chars(P, buf, strlen(buf));
}
static PN p5_realpath(Potion *P, PN cl, PN self, PN path) {
  char buf[4096];
  const char *p = PN_IS_STR(path) && PN_STR_LEN(path) ? p5_cpath(P, path) : ".";
#ifdef _WIN32
  if (!_fullpath(buf, p, sizeof buf)) { p5_oserr(P); return PN_NIL; }
  for (char *s = buf; *s; s++) if (*s == '\\') *s = '/';
#else
  if (!realpath(p, buf)) { p5_oserr(P); return PN_NIL; }
#endif
  return potion_str(P, buf);
}
static PN p5_truncate(Potion *P, PN cl, PN self, PN file, PN len) {
  off_t n = PN_IS_INT(len) ? (off_t)PN_INT(len) : 0;
  int r;
  if (p5_isfh(file)) r = ftruncate(((struct PNFile *)file)->fd, n);
  else
#ifdef _WIN32
    { int fd = open(p5_cpath(P, file), O_WRONLY | O_BINARY); r = fd < 0 ? -1 : chsize(fd, (long)n); if (fd >= 0) close(fd); }
#else
    r = truncate(p5_cpath(P, file), n);
#endif
  return r == 0 ? PN_NUM(1) : p5_oserr(P);
}
/* chmod MODE, LIST: the number of files changed */
static PN p5_chmod(Potion *P, PN cl, PN self, PN mode, PN a, PN b, PN c, PN d, PN e, PN f) {
  PN args[6] = { a, b, c, d, e, f };
  long i, n = 0, m = PN_IS_INT(mode) ? PN_INT(mode) : 0;
  for (i = 0; i < 6; i++) {
    int ok;
    if (args[i] == PN_NIL) continue;
    if (p5_isfh(args[i])) {
#ifdef _WIN32
      ok = 0; errno = ENOSYS;
#else
      ok = fchmod(((struct PNFile *)args[i])->fd, (mode_t)m) == 0;
#endif
    } else ok = chmod(p5_cpath(P, args[i]), (mode_t)m) == 0;
    if (ok) n++; else p5_oserr(P);
  }
  return PN_NUM(n);
}
/* chown UID, GID, LIST (-1 leaves it alone) */
static PN p5_chown(Potion *P, PN cl, PN self, PN uid, PN gid, PN a, PN b, PN c, PN d, PN e, PN f) {
  PN args[6] = { a, b, c, d, e, f };
  long i, n = 0;
#ifdef _WIN32
  errno = ENOSYS; p5_oserr(P); return PN_NUM(0);
#else
  uid_t u = PN_IS_INT(uid) ? (uid_t)PN_INT(uid) : (uid_t)-1;
  gid_t g = PN_IS_INT(gid) ? (gid_t)PN_INT(gid) : (gid_t)-1;
  for (i = 0; i < 6; i++) {
    int ok;
    if (args[i] == PN_NIL) continue;
    ok = p5_isfh(args[i]) ? fchown(((struct PNFile *)args[i])->fd, u, g) == 0 : chown(p5_cpath(P, args[i]), u, g) == 0;
    if (ok) n++; else p5_oserr(P);
  }
  return PN_NUM(n);
#endif
}
static double p5_tsec(PN v) { return PN_IS_INT(v) ? (double)PN_INT(v) : PN_IS_DBL(v) ? PN_DBL(v) : -1; }
/* utime ATIME, MTIME, LIST (both undef: now) */
static PN p5_utime(Potion *P, PN cl, PN self, PN at, PN mt, PN a, PN b, PN c, PN d, PN e, PN f) {
  PN args[6] = { a, b, c, d, e, f };
  long i, n = 0;
  int now = at == PN_NIL && mt == PN_NIL;
  double as = p5_tsec(at), ms = p5_tsec(mt);
#ifdef _WIN32
  struct utimbuf ub;
  ub.actime = (time_t)as; ub.modtime = (time_t)ms;
#else
  struct timeval tv[2];
  tv[0].tv_sec = (time_t)as; tv[0].tv_usec = (long)((as - (double)(time_t)as) * 1e6);
  tv[1].tv_sec = (time_t)ms; tv[1].tv_usec = (long)((ms - (double)(time_t)ms) * 1e6);
#endif
  for (i = 0; i < 6; i++) {
    int ok;
    if (args[i] == PN_NIL) continue;
#ifdef _WIN32
    ok = !p5_isfh(args[i]) && utime(p5_cpath(P, args[i]), now ? NULL : &ub) == 0;
#else
    ok = p5_isfh(args[i]) ? futimes(((struct PNFile *)args[i])->fd, now ? NULL : tv) == 0 : utimes(p5_cpath(P, args[i]), now ? NULL : tv) == 0;
#endif
    if (ok) n++; else p5_oserr(P);
  }
  return PN_NUM(n);
}
/* stat / lstat FILE: the 13 element list (dev ino mode nlink uid gid rdev size atime mtime ctime blksize blocks), empty on failure */
static PN p5_statlist(Potion *P, PN file, int l) {
  struct stat st;
  int ok;
  PN out;
  if (!p5_isfh(file) && !l && p5_is_glob(P, file)) { /* stat(*FH): the glob's handle */
    PN s = p5_tostr(P, file);
    if (PN_IS_STR(s) && PN_STR_LEN(s) > 1 && PN_STR_PTR(s)[0] == '*') { PN h = p5_strfh(P, s); if (h != PN_NIL) file = h; }
  } else if (!l && PN_IS_STR(file) && PN_STR_LEN(file) > 0 && isupper((unsigned char)PN_STR_PTR(file)[0])) { /* stat(FH): a bareword handle */
    PN h = p5_strfh(P, file);
    if (h != PN_NIL) file = h;
  }
  if (p5_is_glob(P, file)) { PN s = p5_tostr(P, file); if (PN_IS_STR(s) && !strcmp(PN_STR_PTR(s), "*main::_")) file = PN_STR("_"); }
  if (PN_IS_STR(file) && PN_STR_LEN(file) == 1 && PN_STR_PTR(file)[0] == '_') { /* stat _: the file of the last stat */
    if (l && !p5_ft_lstat) return potion_send(P->lobby, PN_STR("die"), PN_STR("The stat preceding lstat() wasn't an lstat"));
    ok = lastpath[0] && (l ? lstat(lastpath, &st) : stat(lastpath, &st)) == 0;
    if (!ok) { p5_oserr(P); return PN_TUP0(); }
  } else {
    if (p5_isfh(file)) {
      PN fp = ((struct PNFile *)file)->path;
      ok = fstat(((struct PNFile *)file)->fd, &st) == 0;
      if (PN_IS_STR(fp)) { strncpy(lastpath, PN_STR_PTR(fp), sizeof lastpath - 1); lastpath[sizeof lastpath - 1] = 0; }
      else lastpath[0] = 0;
      l = 0; /* stat of a handle is no lstat */
    } else {
      const char *cp = p5_cpath(P, file);
      ok = (l ? lstat(cp, &st) : stat(cp, &st)) == 0;
      strncpy(lastpath, cp, sizeof lastpath - 1); lastpath[sizeof lastpath - 1] = 0;
    }
    p5_ft_lstat = l;
  }
  if (!ok) { p5_oserr(P); return PN_TUP0(); }
  out = PN_TUP0();
  out = PN_PUSH(out, PN_NUM((long)st.st_dev));
  out = PN_PUSH(out, PN_NUM((long)st.st_ino));
  out = PN_PUSH(out, PN_NUM((long)st.st_mode));
  out = PN_PUSH(out, PN_NUM((long)st.st_nlink));
  out = PN_PUSH(out, PN_NUM((long)st.st_uid));
  out = PN_PUSH(out, PN_NUM((long)st.st_gid));
  out = PN_PUSH(out, PN_NUM((long)st.st_rdev));
  out = PN_PUSH(out, PN_NUM((long)st.st_size));
  out = PN_PUSH(out, PN_NUM((long)st.st_atime));
  out = PN_PUSH(out, PN_NUM((long)st.st_mtime));
  out = PN_PUSH(out, PN_NUM((long)st.st_ctime));
#ifdef _WIN32
  out = PN_PUSH(out, PN_NUM(4096));
  out = PN_PUSH(out, PN_NUM(((long)st.st_size + 511) / 512));
#else
  out = PN_PUSH(out, PN_NUM((long)st.st_blksize));
  out = PN_PUSH(out, PN_NUM((long)st.st_blocks));
#endif
  return out;
}
static PN p5_stat(Potion *P, PN cl, PN self, PN file) { return p5_statlist(P, file, 0); }
static PN p5_lstat(Potion *P, PN cl, PN self, PN file) { return p5_statlist(P, file, 1); }
/* a directory handle is a PNFile with fd -1, the entry names in path and the read position in mode */
/* p5sysopen((PATH, FLAGS [, PERMS])): the handle, or undef with $! set */
static PN p5_sysopen(Potion *P, PN cl, PN self, PN l) {
  PN path = PN_IS_TUPLE(l) && PN_TUPLE_LEN(l) ? PN_TUPLE_AT(l, 0) : PN_NIL;
  int fl = PN_IS_TUPLE(l) && PN_TUPLE_LEN(l) > 1 ? (int)p5_ival(P, PN_TUPLE_AT(l, 1)) : 0;
  int pm = PN_IS_TUPLE(l) && PN_TUPLE_LEN(l) > 2 ? (int)p5_ival(P, PN_TUPLE_AT(l, 2)) : 0666, fd;
  struct PNFile *file;
  path = p5_tostr(P, path);
  if ((fd = open(p5_cstr(P, path), fl | O_BINARY, pm)) == -1) {
    potion_define_global(P, PN_STR("$!"), PN_STR(strerror(errno)));
    return PN_NIL;
  }
  p5_buf(fd, 1);
  file = (struct PNFile *)potion_object_new(P, PN_NIL, PN_VTABLE(PN_TFILE));
  file->fd = fd;
  file->path = path;
  PN_TOUCH(file);
  file->mode = fl;
  return (PN)file;
}
#ifndef _WIN32
/* the user, group, protocol and service databases: NAME is the scalar form (the "other" key), NAMEL the entry as a list */
static PN p5_names(Potion *P, char **v) {
  size_t n = 0;
  char *b;
  PN r;
  int i;
  for (i = 0; v && v[i]; i++) n += strlen(v[i]) + 1;
  if (!(b = malloc(n + 1))) return PN_STR("");
  for (n = 0, i = 0; v && v[i]; i++) { if (i) b[n++] = ' '; strcpy(b + n, v[i]); n += strlen(v[i]); }
  r = p5_chars(P, b, n);
  free(b);
  return r;
}
static PN p5_pwent(Potion *P, struct passwd *w, int list, int byname) {
  PN t, s;
  if (!w) return list ? PN_TUP0() : PN_NIL;
  if (!list) return byname ? PN_NUM(w->pw_uid) : p5_chars(P, w->pw_name, strlen(w->pw_name));
  t = PN_TUP0();
#define P5_ADD(x) do { s = (x); t = PN_PUSH(t, s); } while (0)
  P5_ADD(p5_chars(P, w->pw_name, strlen(w->pw_name)));
  P5_ADD(PN_STR(w->pw_passwd ? w->pw_passwd : ""));
  P5_ADD(PN_NUM(w->pw_uid)); P5_ADD(PN_NUM(w->pw_gid)); P5_ADD(PN_STR("")); P5_ADD(PN_STR(""));
  P5_ADD(p5_chars(P, w->pw_gecos ? w->pw_gecos : "", w->pw_gecos ? strlen(w->pw_gecos) : 0));
  P5_ADD(p5_chars(P, w->pw_dir, strlen(w->pw_dir))); P5_ADD(p5_chars(P, w->pw_shell, strlen(w->pw_shell)));
  return t;
}
static PN p5_grent(Potion *P, struct group *g, int list, int byname) {
  PN t, s;
  if (!g) return list ? PN_TUP0() : PN_NIL;
  if (!list) return byname ? PN_NUM(g->gr_gid) : PN_STR(g->gr_name);
  t = PN_TUP0();
  P5_ADD(PN_STR(g->gr_name)); P5_ADD(PN_STR(g->gr_passwd ? g->gr_passwd : "")); P5_ADD(PN_NUM(g->gr_gid)); P5_ADD(p5_names(P, g->gr_mem));
  return t;
}
static PN p5_protoent(Potion *P, struct protoent *e, int list, int byname) {
  PN t, s;
  if (!e) return list ? PN_TUP0() : PN_NIL;
  if (!list) return byname ? PN_NUM(e->p_proto) : PN_STR(e->p_name);
  t = PN_TUP0();
  P5_ADD(PN_STR(e->p_name)); P5_ADD(p5_names(P, e->p_aliases)); P5_ADD(PN_NUM(e->p_proto));
  return t;
}
static PN p5_servent(Potion *P, struct servent *e, int list) {
  PN t, s;
  if (!e) return list ? PN_TUP0() : PN_NIL;
  if (!list) return PN_NUM(ntohs((unsigned short)e->s_port));
  t = PN_TUP0();
  P5_ADD(PN_STR(e->s_name)); P5_ADD(p5_names(P, e->s_aliases)); P5_ADD(PN_NUM(ntohs((unsigned short)e->s_port))); P5_ADD(PN_STR(e->s_proto));
  return t;
}
#undef P5_ADD
#define P5_DB2(fn, expr) \
  static PN fn(Potion *P, PN cl, PN self, PN k) { int list = 0; return expr; } \
  static PN fn##_l(Potion *P, PN cl, PN self, PN k) { int list = 1; return expr; }
P5_DB2(p5_getpwnam, p5_pwent(P, getpwnam(p5_cstr(P, p5_tostr(P, k))), list, 1))
P5_DB2(p5_getpwuid, p5_pwent(P, getpwuid((uid_t)p5_ival(P, k)), list, 0))
P5_DB2(p5_getgrnam, p5_grent(P, getgrnam(p5_cstr(P, p5_tostr(P, k))), list, 1))
P5_DB2(p5_getgrgid, p5_grent(P, getgrgid((gid_t)p5_ival(P, k)), list, 0))
P5_DB2(p5_getprotobyname, p5_protoent(P, getprotobyname(p5_cstr(P, p5_tostr(P, k))), list, 1))
P5_DB2(p5_getprotobynumber, p5_protoent(P, getprotobynumber((int)p5_ival(P, k)), list, 0))
static PN p5_getservbyname(Potion *P, PN cl, PN self, PN n, PN pr) { return p5_servent(P, getservbyname(p5_cstr(P, p5_tostr(P, n)), p5_cstr(P, p5_tostr(P, pr))), 0); }
static PN p5_getservbyname_l(Potion *P, PN cl, PN self, PN n, PN pr) { return p5_servent(P, getservbyname(p5_cstr(P, p5_tostr(P, n)), p5_cstr(P, p5_tostr(P, pr))), 1); }
static PN p5_getppid(Potion *P, PN cl, PN self) { return PN_NUM(getppid()); }
static PN p5_getpgrp(Potion *P, PN cl, PN self, PN pid) { return PN_NUM(getpgid((pid_t)(pid == PN_P5NOARG || pid == PN_NIL ? 0 : p5_ival(P, pid)))); }
static PN p5_getpriority(Potion *P, PN cl, PN self, PN w, PN who) { return PN_NUM(getpriority((int)p5_ival(P, w), (id_t)p5_ival(P, who))); }
#endif
static PN p5_opendir(Potion *P, PN cl, PN self, PN path) {
  DIR *d = opendir(p5_cpath(P, path));
  struct dirent *de;
  PN names = PN_TUP0();
  struct PNFile *h;
  if (!d) { p5_oserr(P); return PN_NIL; }
  while ((de = readdir(d))) { PN nm = p5_chars(P, de->d_name, strlen(de->d_name)); names = PN_PUSH(names, nm); }
  closedir(d);
  h = (struct PNFile *)potion_object_new(P, PN_NIL, PN_VTABLE(PN_TFILE));
  h->fd = -1;
  h->path = names;
  PN_TOUCH(h);
  h->mode = 0;
  return (PN)h;
}
static int p5_isdirh(PN h) { return PN_IS_PTR(h) && PN_VTYPE(h) == PN_TFILE && ((struct PNFile *)h)->fd == -1 && PN_IS_TUPLE(((struct PNFile *)h)->path); }
static PN p5_readdir(Potion *P, PN cl, PN self) {
  struct PNFile *h = (struct PNFile *)self;
  if (!p5_isdirh(self) || h->mode >= PN_TUPLE_LEN(h->path)) return PN_NIL;
  return PN_TUPLE_AT(h->path, h->mode++);
}
static PN p5_readdirall(Potion *P, PN cl, PN self) {
  struct PNFile *h = (struct PNFile *)self;
  PN out = PN_TUP0();
  if (!p5_isdirh(self)) return out;
  while (h->mode < PN_TUPLE_LEN(h->path)) out = PN_PUSH(out, PN_TUPLE_AT(h->path, h->mode++));
  return out;
}
static PN p5_rewinddir(Potion *P, PN cl, PN self) { if (p5_isdirh(self)) ((struct PNFile *)self)->mode = 0; return PN_NUM(1); }
static PN p5_closedir(Potion *P, PN cl, PN self) {
  if (!p5_isdirh(self)) return PN_FALSE;
  ((struct PNFile *)self)->path = PN_NIL;
  return PN_NUM(1);
}

/* fileno(FH): the file descriptor (STDIN/STDOUT/STDERR are 0/1/2 in the parser), undef for a closed or directory handle */
static PN p5_fileno(Potion *P, PN cl, PN self, PN h) {
  if (PN_IS_STR(h)) h = p5_strfh(P, h);
  if (PN_IS_PTR(h) && PN_VTYPE(h) == PN_TFILE && ((struct PNFile *)h)->fd >= 0) return PN_NUM(((struct PNFile *)h)->fd);
  return PN_NIL;
}
static PN p5_getc(Potion *P, PN cl, PN self, PN h);
/* $fh->NAME(ARGS), STDOUT->NAME, \*FH->NAME: the methods of perl's IO::Handle, IO::Seekable and IO::File.
 * PN_NONE when H is no handle or p2 has no such method. */
PN p5_fh_method(Potion *P, PN h, PN name, PN args) {
  static const char *const nul[] = { "autoflush", "flush", "sync", "blocking", "clearerr", "setbuf", "untaint", NULL };
  char nm[32];
  PN a0;
  PN_SIZE n = PN_IS_TUPLE(args) ? PN_TUPLE_LEN(args) : 0;
  int i;
  if (!PN_IS_STR(name) || PN_STR_LEN(name) >= (PN_SIZE)sizeof nm) return PN_NONE;
  if (p5_is_glob(P, h)) h = p5_tostr(P, h);
  if (PN_IS_STR(h)) {
    const char *s = PN_STR_PTR(h);
    int in = !strcmp(s, "STDIN") || !strcmp(s, "*main::STDIN");
    h = p5_strfh(P, h);
    if (h == PN_NIL && in) h = potion_send(P->lobby, PN_STR("stdin"));
  }
  if (!PN_IS_PTR(h) || PN_VTYPE(h) != PN_TFILE) return PN_NONE;
  strcpy(nm, PN_STR_PTR(name));
  a0 = n ? PN_TUPLE_AT(args, 0) : PN_NIL;
  if (!strcmp(nm, "print") || !strcmp(nm, "say") || !strcmp(nm, "printf")) {
    PN s;
    if (!strcmp(nm, "printf")) {
      PN t = PN_TUP0();
      for (i = 1; i < (int)n; i++) t = PN_PUSH(t, PN_TUPLE_AT(args, i));
      t = potion_send(P->lobby, PN_STR("sprintf"), a0, t, PN_NIL, PN_NIL, PN_NIL, PN_NIL, PN_NIL);
      return p5_write(P, h, t);
    }
    { PN sep, l = args;
      if (!n) { l = potion_send(P->lobby, PN_STR("$_")); l = PN_PUSH(PN_TUP0(), l); }
      sep = potion_send(P->lobby, PN_STR("$,"));
      s = potion_send(l, PN_STR("p5joins"), sep); }
    return potion_send(h, nm[0] == 's' ? PN_STR("p5say") : PN_STR("p5print"), s);
  }
  for (i = 0; nul[i]; i++) if (!strcmp(nm, nul[i])) { fflush(stdout); return PN_NUM(1); } /* p2's handles are not buffered */
  if (!strcmp(nm, "getlines")) { PN l = p5_read_all(P, PN_NIL, h); return potion_send(P->lobby, PN_STR("p5listret"), l, PN_FALSE); }
  if (!strcmp(nm, "getline")) return p5_readline(P, PN_NIL, h);
  if (!strcmp(nm, "getc")) return p5_getc(P, PN_NIL, h, h);
  if (!strcmp(nm, "fileno")) return p5_fileno(P, PN_NIL, h, h);
  if (!strcmp(nm, "opened")) return ((struct PNFile *)h)->fd >= 0 ? PN_NUM(1) : PN_STR("");
  if (!strcmp(nm, "error")) return PN_NUM(0);
  if (!strcmp(nm, "close")) return p5_close(P, PN_NIL, h);
  if (!strcmp(nm, "seek")) return p5_seek(P, PN_NIL, h, a0, n > 1 ? PN_TUPLE_AT(args, 1) : PN_NUM(0));
  if (!strcmp(nm, "tell")) return p5_tell(P, PN_NIL, h);
  if (!strcmp(nm, "eof")) return p5_eof(P, PN_NIL, h);
  if (!strcmp(nm, "binmode")) return p5_binmode(P, PN_NIL, h, a0);
  return PN_NONE;
}
/* getc(FH): the next byte as a one character string, undef at the end */
static PN p5_getc(Potion *P, PN cl, PN self, PN h) {
  struct PNFile *f;
  struct p5buf *pb;
  if (PN_IS_STR(h)) h = p5_strfh(P, h);
  f = (struct PNFile *)h;
  if (!(PN_IS_PTR(h) && PN_VTYPE(h) == PN_TFILE) || f->fd < 0) return PN_NIL;
  pb = p5_buf(f->fd, 0);
  if (pb->pos >= pb->len && !p5_fill(f)) return PN_NIL;
  pb = p5_buf(f->fd, 0);
  { long l = 1;
    if (pb->utf8) { unsigned char b = (unsigned char)pb->b[pb->pos]; l = b < 0xC0 ? 1 : b < 0xE0 ? 2 : b < 0xF0 ? 3 : 4; }
    while (pb->pos + l > pb->len && p5_fill(f)) pb = p5_buf(f->fd, 0);
    if (pb->pos + l > pb->len) l = 1;
    pb->pos += l;
    return p5_in(P, f->fd, pb->b + pb->pos - l, l); }
}
/* flock(FH, OP): advisory lock, 1 or false */
static PN p5_flock(Potion *P, PN cl, PN self, PN h, PN op) {
#if defined(_WIN32) || !defined(LOCK_SH)
  return PN_IS_PTR(h) && PN_VTYPE(h) == PN_TFILE ? PN_NUM(1) : PN_FALSE;
#else
  int r;
  if (!(PN_IS_PTR(h) && PN_VTYPE(h) == PN_TFILE) || ((struct PNFile *)h)->fd < 0) return PN_FALSE;
  while ((r = flock(((struct PNFile *)h)->fd, PN_IS_INT(op) ? (int)PN_INT(op) : LOCK_SH)) == -1 && errno == EINTR) ;
  return r == 0 ? PN_NUM(1) : p5_oserr(P);
#endif
}

/* glob in list context (@a = glob('..'), the list of a call): all the files matching
 * the blank separated patterns, sorted per pattern; a pattern without wildcards is
 * returned as it is (braces and ~ are expanded) */
static PN p5_glob_list(Potion *P, PN pat) {
  PN out = PN_TUP0(), sv = p5_tostr(P, pat);
  char *copy, *tok, *save = NULL;
  if (!PN_IS_STR(sv)) return out;
  { size_t cn; copy = p5_octets(P, sv, &cn, NULL); }
  for (tok = strtok_r(copy, " \t\n", &save); tok; tok = strtok_r(NULL, " \t\n", &save)) {
#ifdef _WIN32
    { PN gp = p5_chars(P, tok, strlen(tok)); out = PN_PUSH(out, gp); }
#else
    glob_t g;
    size_t i;
    int fl = 0;
# ifdef GLOB_NOMAGIC
    fl |= GLOB_NOMAGIC;
# endif
# ifdef GLOB_BRACE
    fl |= GLOB_BRACE;
# endif
# ifdef GLOB_TILDE
    fl |= GLOB_TILDE;
# endif
    memset(&g, 0, sizeof g);
    if (glob(tok, fl, NULL, &g) == 0)
      for (i = 0; i < g.gl_pathc; i++) { PN gp = p5_chars(P, g.gl_pathv[i], strlen(g.gl_pathv[i])); out = PN_PUSH(out, gp); }
    globfree(&g);
#endif
  }
  free(copy);
  return out;
}

/* glob state: pattern string => (matches, pos). Scalar context: `glob('..')` is an
 * iterator, the next match per call, undef at the end, and the next call after the
 * exhaustion restarts at the beginning (perl keeps the state per source location;
 * keying it on the pattern string makes separate statements with the same pattern
 * continue where the previous one stopped, a documented divergence). Without the
 * iterator `while (my $f = glob('..'))` looped forever (the match list, always
 * truthy, re-returned as one value). */
static PN p5_glob_tab;
static PN p5_globtab(Potion *P) {
  if (!p5_glob_tab) { p5_glob_tab = potion_table_empty(P); potion_gc_root(P, &p5_glob_tab); }
  return p5_glob_tab;
}
static PN p5_glob(Potion *P, PN cl, PN self, PN pat) {
  PN sv = p5_tostr(P, pat);
  if (!PN_IS_STR(sv) || !PN_STR_LEN(sv)) return PN_NIL;
  PN tab = p5_globtab(P);
  PN e = potion_table_at(P, PN_NIL, tab, sv);
  if (!e) {
    e = PN_PUSH(PN_TUP0(), p5_glob_list(P, pat));
    e = PN_PUSH(e, PN_NUM(0));
    potion_table_put(P, PN_NIL, tab, sv, e);
  }
  PN m = PN_TUPLE_AT(e, 0);
  long pos = PN_INT(PN_TUPLE_AT(e, 1));
  if (pos >= PN_TUPLE_LEN(m)) {
    PN_TUPLE_AT(e, 1) = PN_NUM(0);
    return PN_NIL;
  }
  PN r = PN_TUPLE_AT(m, pos);
  PN_TUPLE_AT(e, 1) = PN_NUM(pos + 1);
  return r;
}
static PN p5_globall(Potion *P, PN cl, PN self, PN pat) {
  return p5_glob_list(P, pat);
}

static PN p5_eof_nil(Potion *P, PN cl, PN self) { return PN_TRUE; } /* eof on a handle that was never opened */

void p5_file_init(Potion *P) {
  p5_fileP = P;
  { int i; for (i = 0; i < P5_MEMFDS; i++) { p5_memrefs[i] = PN_NIL; potion_gc_root(P, &p5_memrefs[i]); } }
  potion_define_global(P, PN_STR("$/"), PN_STR("\n")); /* the input record separator */
#ifndef _WIN32
  { /* $< $> the user ids, $( $) the group id and the list of groups */
    gid_t gs[64];
    char b[1024];
    int i, n = getgroups(64, gs), k, r;
    potion_define_global(P, PN_STR("$<"), PN_NUM(getuid()));
    potion_define_global(P, PN_STR("$>"), PN_NUM(geteuid()));
    for (r = 0; r < 2; r++) {
      k = snprintf(b, sizeof b, "%ld", (long)(r ? getegid() : getgid()));
      for (i = 0; i < n && k < (int)sizeof b - 24; i++) k += snprintf(b + k, sizeof b - k, " %ld", (long)gs[i]);
      potion_define_global(P, r ? PN_STR("$)") : PN_STR("$("), potion_str(P, b));
    }
  }
#endif
  potion_define_global(P, PN_STR("*ARGV"), PN_NIL);
  potion_define_global(P, PN_STR("$ARGV"), PN_NIL);
  potion_define_global(P, PN_STR("$P5::ARGV_LIST"), PN_NIL);
  potion_define_global(P, PN_STR("*P5::SELECTED"), PN_NIL);
  potion_method(P->lobby, "select", p5_select, "|fh=o,b=o,c=o,d=o"); /* select: no argument (the VM checks the arity) */
  potion_method(P->lobby, "p5ftest", p5_ftest, "op=o,arg=o");
  potion_method(P->lobby, "p5data", p5_data, "text=o");
  potion_method(P->lobby, "p5argvread", p5_argv_read, "argv=o");
  potion_method(P->lobby, "p5argveof", p5_argv_eof, "argv=o");
  potion_method(P->lobby, "p5argvall", p5_argv_all, "argv=o");
  PN file_vt = PN_VTABLE(PN_TFILE);
  potion_method(P->lobby, "p5open2", p5_open2, "spec=o");
  potion_method(P->lobby, "p5open3", p5_open3, "mode=o,path=o");
  potion_method(P->lobby, "p5openval", p5_openval, "h=o");
  potion_method(P->lobby, "p5symfh", p5_symfh, "old=o,h=o");
  potion_method(P->lobby, "p5pipe", p5_pipe, 0);
  potion_method(P->lobby, "p5pipew", p5_pipew, 0);
  potion_method(P->lobby, "p5symkeep", p5_symkeep, "old=o,h=o");
  { PN svt = PN_VTABLE(PN_TSTRING);
    potion_method(svt, "p5readline", p5_str_readline, 0);
    potion_method(svt, "p5eof", p5_str_eof, 0);
    potion_method(svt, "p5close", p5_str_close, 0);
    potion_method(svt, "p5print", p5_str_print, "str=o");
    potion_method(svt, "p5say", p5_str_say, "str=o");
    potion_method(svt, "p5seek", p5_str_seek, "pos=o,whence=o");
    potion_method(svt, "p5sysseek", p5_str_sysseek, "pos=o,whence=o");
    potion_method(svt, "p5readall", p5_str_readall, 0);
    potion_method(svt, "p5binmode", p5_str_binmode, "layer=o");
    potion_method(svt, "p5readbuf", p5_str_readbuf, "buf=o,len=o,off=o");
    potion_method(svt, "p5syswrite", p5_str_syswrite, "data=o,len=o,off=o");
    potion_method(svt, "p5tell", p5_str_tell, 0); }
  potion_gc_root(P, &p5_fh_labels);
  p5_fh_labels = potion_table_empty(P);
  potion_method(P->lobby, "p5fhlabel", p5_fhlabel, "fh=o,name=o");
  potion_method(file_vt, "p5readline", p5_readline, 0);
  potion_method(file_vt, "p5readall", p5_read_all, 0);
  potion_method(file_vt, "p5eof", p5_eof, 0);
  potion_method(P->lobby, "p5eofl", p5_eof_last, 0);
  potion_method(file_vt, "p5print", p5_print, "str=o");
  potion_method(file_vt, "p5say", p5_say, "str=o");
  potion_method(file_vt, "p5close", p5_close, 0);
  potion_method(file_vt, "p5seek", p5_seek, "pos=o,whence=o");
  potion_method(file_vt, "p5sysseek", p5_sysseek, "pos=o,whence=o");
  potion_method(file_vt, "p5tell", p5_tell, 0);
  potion_method(P->lobby, "p5srcchars", p5_srcchars, "code=o");
  potion_method(P->lobby, "p5chars", p5_charsn, "s=o");
  potion_method(P->lobby, "p5useopen", p5_useopen, "list=o");
  potion_method(file_vt, "p5binmode", p5_binmode, "layer=o");
  /* $fh->seek(..) / ->tell / ->eof / ->binmode / ->getline (IO::Handle methods; the core has close/read/write/print) */
  potion_method(file_vt, "seek", p5_seek, "pos=o,whence=o");
  potion_method(file_vt, "tell", p5_tell, 0);
  potion_method(file_vt, "eof", p5_eof, 0);
  potion_method(file_vt, "binmode", p5_binmode, "layer=o");
  potion_method(file_vt, "getline", p5_readline, 0);
  potion_method(file_vt, "p5readbuf", p5_readbuf, "buf=o,len=o,off=o");
  potion_method(file_vt, "p5syswrite", p5_syswrite, "data=o,len=o,off=o");
  potion_method(P->lobby, "p5readn", p5_readn, "x=o");
  potion_method(P->lobby, "glob", p5_glob, "pat=o");
  potion_method(P->lobby, "p5globall", p5_globall, "pat=o");   /* list context: all the matches */
  potion_method(PN_VTABLE(PN_TNIL), "p5eof", p5_eof_nil, 0);
  potion_method(PN_VTABLE(PN_TNIL), "p5tell", p5_tell_nil, 0); /* tell(UNOPENED): -1 */
  potion_method(PN_VTABLE(PN_TNIL), "p5print", p5_print_nil, "str=o");
  potion_method(PN_VTABLE(PN_TNIL), "p5say", p5_print_nil, "str=o");
  potion_method(PN_VTABLE(PN_TNIL), "p5binmode", p5_binmode_nil, "layer=o");
  potion_method(PN_VTABLE(PN_TNIL), "p5readbuf", p5_readbuf_nil, "buf=o,len=o,off=o");
  potion_method(P->lobby, "fileno", p5_fileno, "h=o");
  potion_method(P->lobby, "getc", p5_getc, "h=o");
  potion_method(P->lobby, "flock", p5_flock, "h=o,op=o");
  potion_method(P->lobby, "mkdir", p5_mkdir, "path=o,mode=o");
  potion_method(P->lobby, "rmdir", p5_rmdir, "path=o");
  potion_method(P->lobby, "chdir", p5_chdir, "path=o");
  potion_method(P->lobby, "p5homedir", p5_homedir, 0);
  potion_method(P->lobby, "rename", p5_rename, "a=o,b=o");
  potion_method(P->lobby, "link", p5_link, "a=o,b=o");
  potion_method(P->lobby, "symlink", p5_symlink, "a=o,b=o");
  potion_method(P->lobby, "readlink", p5_readlink, "path=o");
  potion_method(P->lobby, "p5uname", p5_uname, "x=o");
  potion_method(P->lobby, "p5strerror", p5_strerror, "n=o");
  potion_method(P->lobby, "p5dup", p5_dup, "fd=o,to=o");
  potion_method(P->lobby, "p5fdclose", p5_fdclose, "fd=o");
  potion_method(P->lobby, "p5fastexit", p5_fastexit, "n=o");
  potion_method(P->lobby, "p5getcwd", p5_getcwd, "x=o"); /* the unused parameter: no getter (p5times) */
  potion_method(P->lobby, "p5realpath", p5_realpath, "path=o");
  potion_method(P->lobby, "truncate", p5_truncate, "file=o,len=o");
  potion_method(P->lobby, "chmod", p5_chmod, "mode=o,a=o,b=o,c=o,d=o,e=o,f=o");
  potion_method(P->lobby, "chown", p5_chown, "uid=o,gid=o,a=o,b=o,c=o,d=o,e=o,f=o");
  potion_method(P->lobby, "utime", p5_utime, "at=o,mt=o,a=o,b=o,c=o,d=o,e=o,f=o");
  potion_method(P->lobby, "p5sysopen", p5_sysopen, "l=o");
#ifndef _WIN32
#define P5_DBM(n, fn) potion_method(P->lobby, n, fn, "k=o"); potion_method(P->lobby, n "L", fn##_l, "k=o")
  P5_DBM("getpwnam", p5_getpwnam);
  P5_DBM("getpwuid", p5_getpwuid);
  P5_DBM("getgrnam", p5_getgrnam);
  P5_DBM("getgrgid", p5_getgrgid);
  P5_DBM("getprotobyname", p5_getprotobyname);
  P5_DBM("getprotobynumber", p5_getprotobynumber);
#undef P5_DBM
  potion_method(P->lobby, "getservbyname", p5_getservbyname, "n=o,p=o");
  potion_method(P->lobby, "getservbynameL", p5_getservbyname_l, "n=o,p=o");
  potion_method(P->lobby, "getppid", p5_getppid, 0);
  potion_method(P->lobby, "getpgrp", p5_getpgrp, "|pid=o");
  potion_method(P->lobby, "getpriority", p5_getpriority, "w=o,who=o");
#endif
  potion_method(P->lobby, "stat", p5_stat, "file=o");
  potion_method(P->lobby, "lstat", p5_lstat, "file=o");
  potion_method(P->lobby, "opendir", p5_opendir, "path=o");
  potion_method(file_vt, "p5readdir", p5_readdir, 0);
  potion_method(file_vt, "p5readdirall", p5_readdirall, 0);
  potion_method(file_vt, "p5rewinddir", p5_rewinddir, 0);
  potion_method(file_vt, "p5closedir", p5_closedir, 0);
  p5_std_in(P);
}
