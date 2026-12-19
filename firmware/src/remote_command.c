#include "remote_command.h"
#include <string.h>

static uint32_t number(const char *line,size_t length,size_t *at)
{
    uint32_t value=0;
    while (*at<length && line[*at]>='0' && line[*at]<='9') {
        unsigned digit=(unsigned)(line[(*at)++]-'0');
        if (value>(UINT32_MAX-digit)/10) return 0;
        value=value*10+digit;
    }
    if (*at==length || line[(*at)++]!=' ') return 0;
    return value;
}

bool remote_command_parse(const char *line,size_t length,remote_command_t *command)
{
    static const char *const names[]={
        [COMMAND_SAMPLE]="snapshot",
        [COMMAND_NORMAL]="logs-normal",[COMMAND_WARNINGS]="logs-warnings"
    };
    if (length<9 || memcmp(line,"run ",4)) return false;
    size_t at=4;
    uint32_t id=number(line,length,&at);
    if (!id) return false;
    uint32_t lease=number(line,length,&at);
    if (!lease) return false;
    for (unsigned i=0;i<sizeof names/sizeof *names;++i) {
        if (length-at==strlen(names[i]) && !memcmp(line+at,names[i],length-at)) {
            command->id=id;
            command->lease=lease;
            command->operation=(remote_operation_t)i;
            return true;
        }
    }
    return false;
}

bool remote_command_authorized(unsigned session,unsigned granted,uint32_t now,uint32_t expires)
{
    return session && session==granted && (int32_t)(expires-now)>0;
}
