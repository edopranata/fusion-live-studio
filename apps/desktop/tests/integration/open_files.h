#pragma once

#include <QtGlobal>

#ifndef Q_OS_WIN
#include <fcntl.h>
#endif

namespace fusion::test {

// Number of open files of this process, or 0 where it is not counted (Windows). Every
// pipeline holds some for its message bus, so a pipeline that is never freed shows here.
inline int openFileCount()
{
    int count = 0;
#ifndef Q_OS_WIN
    for (int fd = 0; fd < 4096; ++fd) {
        if (fcntl(fd, F_GETFD) != -1) {
            ++count;
        }
    }
#endif
    return count;
}

} // namespace fusion::test
