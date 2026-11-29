#include <strings.h>
#include <string.h>

int pod_log_number(const char *name)
{
    if (!name || strlen(name) != 12 || (name[0] != 'L' && name[0] != 'l') ||
        strcasecmp(name + 8, ".BIN") != 0) return -1;
    int number = 0;
    for (unsigned i = 1; i < 8; ++i) {
        if (name[i] < '0' || name[i] > '9') return -1;
        number = number * 10 + (name[i] - '0');
    }
    return number;
}
