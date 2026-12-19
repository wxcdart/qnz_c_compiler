#include <sys/time.h>

int main(void) {
    struct timeval now;
    if (gettimeofday(&now, 0) != 0 || now.tv_sec <= 0 ||
        now.tv_usec < 0 || now.tv_usec >= 1000000) return 1;

    fd_set readfds;
    FD_ZERO(&readfds);
    FD_SET(0, &readfds);
    if (!FD_ISSET(0, &readfds)) return 2;
    FD_CLR(0, &readfds);
    if (FD_ISSET(0, &readfds)) return 3;

    struct timeval immediate = {0};
    return select(0, &readfds, 0, 0, &immediate) != 0;
}
