#include "remote_command.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <string.h>

void test_remote_command(void)
{
    remote_command_t command={0};
    const char *valid="run 4294967295 42 snapshot";
    assert(remote_command_parse(valid,strlen(valid),&command));
    assert(command.id==UINT32_MAX && command.lease==42 && command.operation==COMMAND_SAMPLE);
    const char *const rejected[]={
        "run 0 1 snapshot","run -1 1 snapshot","run 4294967296 1 snapshot","run 7 1 snapshot now",
        "run 7 1 raw-input","run 7 1 reboot","run 7  1 logs-normal","run 7 1 logs-normal\r",
        "run 7 logs-normal","run 7 0 logs-normal","run 7 4294967296 logs-normal"
    };
    for (unsigned i=0;i<sizeof rejected/sizeof *rejected;++i)
        assert(!remote_command_parse(rejected[i],strlen(rejected[i]),&command));
    assert(!remote_command_authorized(0,0,100,200));
    assert(!remote_command_authorized(7,0,100,200));
    assert(!remote_command_authorized(8,7,100,200));
    assert(remote_command_authorized(7,7,100,200));
    assert(!remote_command_authorized(7,7,200,200));
    assert(remote_command_authorized(7,7,UINT32_MAX-10,10));
    assert(!remote_command_authorized(7,7,11,10));
}
