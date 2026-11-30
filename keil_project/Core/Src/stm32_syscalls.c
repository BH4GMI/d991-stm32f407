#include <stddef.h>
#include <errno.h>
#include <string.h>
#include <sys/stat.h>

int _close(int file)
{
    (void)file;
    return -1;
}

int _lseek(int file, int offset, int whence)
{
    (void)file;
    (void)offset;
    (void)whence;
    return -1;
}

int _read(int file, char *buffer, int length)
{
    (void)file;
    (void)buffer;
    (void)length;
    return 0;
}

int _write(int file, const char *buffer, int length)
{
    (void)file;
    (void)buffer;
    return length;
}

int _fstat(int file, struct stat *status)
{
    if (status == NULL || file < 0 || file > 2) {
        errno = EBADF;
        return -1;
    }
    memset(status, 0, sizeof(*status));
    status->st_mode = S_IFCHR;
    return 0;
}

int _isatty(int file)
{
    return file >= 0 && file <= 2;
}

int _getpid(void)
{
    return 1;
}

int _kill(int pid, int signal)
{
    (void)pid;
    (void)signal;
    errno = EINVAL;
    return -1;
}
