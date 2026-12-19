// Test-only loopback adapter. The fixture has a fresh working directory.
#include "ftp_server.h"
#include <winsock2.h>
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <locale.h>

static bool running(void) { return GetFileAttributesA("stop")==INVALID_FILE_ATTRIBUTES; }
static unsigned now(void) { return (unsigned)GetTickCount(); }
static bool consent(const share_view_t *view)
{
    (void)view;
    puts("confirm"); fflush(stdout);
    return GetFileAttributesA("deny")==INVALID_FILE_ATTRIBUTES;
}
static void publish(const share_view_t *view)
{
    if (view->phase==SHARE_LISTEN) { puts("ready"); fflush(stdout); }
}

int main(int argc,char **argv)
{
    WSADATA data;
    setlocale(LC_ALL,".UTF8");
    if (argc!=2 || WSAStartup(MAKEWORD(2,2),&data)) return 1;
    ftp_host_t host={.root="card",.port=(uint16_t)atoi(argv[1]),.ip=htonl(INADDR_LOOPBACK),
                     .mask=htonl(0xffffffffu),.view.code="01234567",
                     .clock_ms=now,.running=running,.publish=publish,.confirm=consent};
    ftp_result_t result=ftp_serve(&host);
    printf("exit %d received %llu sent %llu\n",result,host.view.received,host.view.sent);
    WSACleanup();
    return result==FTP_FAILED;
}
