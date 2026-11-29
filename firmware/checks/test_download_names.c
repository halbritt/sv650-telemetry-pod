#include <assert.h>
#include <string.h>
#include <stdio.h>
int pod_log_number(const char *name);
int main(void)
{
    assert(pod_log_number(NULL) == -1);
    assert(pod_log_number("l0000000.bin") == 0);
    assert(pod_log_number("L9999999.BIN") == 9999999);
    const char *bad[] = { "", "..", "/L0000000.BIN", "L0000000.BIN/", "L0000000.BIN?",
        "L0000000.BAD", "%2e%2e%2f", "L-000001.BIN", "L0000000.BIN?x=1" };
    for (unsigned i = 0; i < sizeof(bad)/sizeof(bad[0]); ++i) assert(pod_log_number(bad[i]) == -1);
    for (int number=0; number<=9999999; number+=31) {
        char name[13];
        snprintf(name,sizeof(name),"L%07d.BIN",number);
        assert(pod_log_number(name)==number);
    }
    for (int i=1; i<=7; ++i) for (int byte=1; byte<=255; ++byte) {
        char name[] = "L0000000.BIN";
        name[i] = (char)byte;
        if (byte<'0' || byte>'9') assert(pod_log_number(name)==-1);
    }
    puts("Log filename validation passed");
    return 0;
}
