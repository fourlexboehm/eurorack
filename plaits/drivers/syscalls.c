// Minimal syscalls for bare-metal builds (Brains SRAM app).

#if defined(PLAITSHW_BRAINS)

#include <errno.h>
#include <stddef.h>
#include <sys/stat.h>
#include <unistd.h>

extern char _end;     // Provided by linker.
extern char _estack;  // Provided by linker.

void* _sbrk(ptrdiff_t incr) {
  static char* heap_end;
  if (!heap_end) {
    heap_end = &_end;
  }
  char* prev = heap_end;
  if (heap_end + incr > &_estack) {
    errno = ENOMEM;
    return (void*)-1;
  }
  heap_end += incr;
  return (void*)prev;
}

int _write(int file, const char* ptr, int len) {
  (void)file;
  (void)ptr;
  return len;
}

int _read(int file, char* ptr, int len) {
  (void)file;
  (void)ptr;
  (void)len;
  errno = EINVAL;
  return -1;
}

int _close(int file) {
  (void)file;
  return -1;
}

int _lseek(int file, int ptr, int dir) {
  (void)file;
  (void)ptr;
  (void)dir;
  return 0;
}

int _fstat(int file, struct stat* st) {
  (void)file;
  if (!st) {
    errno = EINVAL;
    return -1;
  }
  st->st_mode = S_IFCHR;
  return 0;
}

int _isatty(int file) {
  (void)file;
  return 1;
}

int _kill(int pid, int sig) {
  (void)pid;
  (void)sig;
  errno = EINVAL;
  return -1;
}

int _getpid(void) {
  return 1;
}

void _exit(int status) {
  (void)status;
  while (1) {
  }
}

#endif  // PLAITSHW_BRAINS
