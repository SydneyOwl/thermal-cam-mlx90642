// Passive FTP only. The card worker owns every socket and file, including
// secondary connections that GUI clients use for their transfer queues.
#include "ftp_server.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <errno.h>
#include <stdarg.h>
#include <fcntl.h>
#include <dirent.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <io.h>
#include <direct.h>
typedef SOCKET sock_t;
#define close_socket closesocket
#define make_dir(p) _mkdir(p)
#define sync_fd _commit
#define allocate(n) calloc(1,n)
#else
#include "lwip/sockets.h"
#include "esp_heap_caps.h"
typedef int sock_t;
#define INVALID_SOCKET (-1)
#define close_socket close
#define make_dir(p) mkdir(p,0777)
#define sync_fd fsync
#define allocate(n) heap_caps_calloc(1,n,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT)
#endif
#ifndef O_BINARY
#define O_BINARY 0
#endif

enum { CLIENTS=3, PATH_BYTES=256, LINE=640, BLOCK=8192, LOGIN_MS=180000, IDLE_MS=300000 };
typedef struct {
    sock_t ctrl,passive;
    uint32_t ip,activity;
    char cwd[PATH_BYTES],from[PATH_BYTES],line[LINE];
    unsigned length;
    bool user,logged,bad_line,renaming;
    long restart;
} client_t;

typedef struct {
    ftp_host_t *host;
    client_t clients[CLIENTS];
    uint32_t peer,active,last_update;
    unsigned attempts,serial;
    bool denied;
    char path[PATH_BYTES],leaf[PATH_BYTES],temp[PATH_BYTES],backup[PATH_BYTES];
    char block[BLOCK],response[LINE];
} server_t;

static void release(sock_t *fd)
{
    if (*fd!=INVALID_SOCKET) close_socket(*fd);
    *fd=INVALID_SOCKET;
}

static void disconnect(client_t *c)
{
    release(&c->passive);
    release(&c->ctrl);
    memset(c,0,sizeof *c);
    c->ctrl=c->passive=INVALID_SOCKET;
}

static void timeout(sock_t fd)
{
#ifdef _WIN32
    DWORD delay=4000;
#else
    struct timeval delay={.tv_sec=4};
#endif
    setsockopt(fd,SOL_SOCKET,SO_SNDTIMEO,(const void *)&delay,sizeof delay);
    setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,(const void *)&delay,sizeof delay);
    int yes=1;
    setsockopt(fd,IPPROTO_TCP,TCP_NODELAY,(const void *)&yes,sizeof yes);
}

static sock_t listener(uint32_t ip,uint16_t port)
{
    sock_t fd=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);
    if (fd==INVALID_SOCKET) return fd;
    struct sockaddr_in local={.sin_family=AF_INET,.sin_port=htons(port)};
    local.sin_addr.s_addr=ip;
    int yes=1;
    if (port) setsockopt(fd,SOL_SOCKET,SO_REUSEADDR,(const void *)&yes,sizeof yes);
    if (bind(fd,(struct sockaddr *)&local,sizeof local) || listen(fd,CLIENTS)) release(&fd);
    return fd;
}

static bool send_all(sock_t fd,const char *buf,size_t size)
{
    while (size) {
        int n=send(fd,buf,(int)size,0);
        if (n<=0) return false;
        buf+=n; size-=n;
    }
    return true;
}

static bool reply(server_t *s,client_t *c,const char *fmt,...)
{
    va_list ap;
    va_start(ap,fmt);
    int n=vsnprintf(s->response,sizeof s->response-2,fmt,ap);
    va_end(ap);
    if (n<0 || n>=(int)sizeof s->response-2) return false;
    memcpy(s->response+n,"\r\n",2);
    return send_all(c->ctrl,s->response,n+2);
}

static void activity(server_t *s,client_t *c)
{
    c->activity=s->active=s->host->clock_ms();
    if (s->active-s->last_update>=300) {
        s->last_update=s->active;
        s->host->publish(&s->host->view);
    }
}

// FAT has no symlinks. Resolve each segment before prepending the fixed VFS
// mount point. Reject control bytes, FAT aliases ending in dot/space, and
// overlong UTF-8 encodings (including encoded separators and embedded NUL).
static bool component(const char *p,size_t len)
{
    if (!len || p[len-1]=='.' || p[len-1]==' ') return false;
    for (size_t i=0;i<len;) {
        unsigned a=(unsigned char)p[i++];
        if (a<128) {
            if (a<32 || a==127 || strchr("\\:*?\"<>|",a)) return false;
            continue;
        }
        if (a<194 || a>244) return false;
        unsigned n=a<224 ? 1 : a<240 ? 2 : 3;
        unsigned value=a&(0x7f>>(n+1));
        if (i+n>len) return false;
        for (unsigned j=0;j<n;j++) {
            unsigned b=(unsigned char)p[i++];
            if ((b&192)!=128) return false;
            value=(value<<6)|(b&63);
        }
        if ((n==2 && value<2048) || (n==3 && value<65536) ||
            (value>=0xd800 && value<=0xdfff) || value>0x10ffff) return false;
    }
    return true;
}

static bool resolve(server_t *s,const client_t *c,const char *arg,bool mutate)
{
    const char *root=s->host->root;
    size_t base=strlen(root);
    char *out=s->path;
    strcpy(out,root);
    if (arg[0]!='/' && strcmp(c->cwd,"/")) strcat(out,c->cwd);
    size_t used=strlen(out);
    bool leaf=false;
    while (*arg) {
        if (*arg=='/') { ++arg; continue; }
        size_t n=strcspn(arg,"/");
        leaf=false;
        if (n==2 && !memcmp(arg,"..",2)) {
            if (used==base) return false;
            while (used>base && out[--used]!='/') {}
        } else if (n!=1 || arg[0]!='.') {
            if (!component(arg,n) || used+1+n>=PATH_BYTES) return false;
            out[used++]='/';
            memcpy(out+used,arg,n);
            used+=n;
            leaf=true;
        }
        arg+=n;
    }
    out[used]=0;
    return !mutate || (leaf && used>base);
}

static const char *visible(server_t *s)
{
    const char *p=s->path+strlen(s->host->root);
    return *p ? p : "/";
}

static bool directory(server_t *s,struct stat *st)
{
    // FAT f_stat cannot represent its root.
    if (!strcmp(s->path,s->host->root)) {
        memset(st,0,sizeof *st);
        st->st_mode=S_IFDIR;
        return true;
    }
    return !stat(s->path,st) && S_ISDIR(st->st_mode);
}

static bool passive(server_t *s,client_t *c,bool extended)
{
    release(&c->passive);
    c->passive=listener(s->host->ip,0);
    struct sockaddr_in local;
    socklen_t len=sizeof local;
    if (c->passive==INVALID_SOCKET || getsockname(c->passive,(struct sockaddr *)&local,&len)) {
        release(&c->passive);
        return reply(s,c,"425 Cannot listen");
    }
    unsigned port=ntohs(local.sin_port);
    if (extended) return reply(s,c,"229 Entering Extended Passive Mode (|||%u|)",port);
    const unsigned char *b=(const unsigned char *)&s->host->ip;
    return reply(s,c,"227 Entering Passive Mode (%u,%u,%u,%u,%u,%u)",b[0],b[1],b[2],b[3],port>>8,port&255);
}

static int readable(sock_t fd,int ms)
{
    fd_set set;
    FD_ZERO(&set);
    FD_SET(fd,&set);
    struct timeval wait={.tv_sec=ms/1000,.tv_usec=(ms%1000)*1000};
    return select((int)fd+1,&set,NULL,NULL,&wait);
}

static sock_t data_connection(server_t *s,client_t *c)
{
    uint32_t start=s->host->clock_ms();
    while (s->host->running() && s->host->clock_ms()-start<10000) {
        int ready=readable(c->passive,150);
        if (ready<0) break;
        if (!ready) continue;
        struct sockaddr_in peer;
        socklen_t len=sizeof peer;
        sock_t fd=accept(c->passive,(struct sockaddr *)&peer,&len);
        if (fd==INVALID_SOCKET) break;
        if (peer.sin_addr.s_addr==c->ip) { timeout(fd); return fd; }
        release(&fd);
    }
    return INVALID_SOCKET;
}

static bool stamp(char *out,size_t size,const struct stat *st,bool machine)
{
    struct tm t;
#ifdef _WIN32
    if (gmtime_s(&t,&st->st_mtime)) return false;
#else
    if (!gmtime_r(&st->st_mtime,&t)) return false;
#endif
    return strftime(out,size,machine ? "%Y%m%d%H%M%S" : "%b %d %H:%M",&t)!=0;
}

static int describe(char *out,size_t size,const struct stat *st,const char *name,bool machine)
{
    char date[32];
    if (!stamp(date,sizeof date,st,machine)) return -1;
    bool dir=S_ISDIR(st->st_mode);
    unsigned long long bytes=dir ? 0 : (unsigned long long)st->st_size;
    if (machine) return snprintf(out,size,"type=%s;size=%llu;modify=%s; %s\r\n",dir?"dir":"file",bytes,date,name);
    return snprintf(out,size,"%crw%crw-rw- 1 mlx mlx %llu %s %s\r\n",dir?'d':'-',dir?'x':'-',bytes,date,name);
}

static bool list(server_t *s,client_t *c,sock_t data,bool machine,bool names)
{
    DIR *dir=opendir(s->path);
    if (!dir) return false;
    bool ok=false;
    size_t used=0;
    while (s->host->running()) {
        errno=0;
        struct dirent *e=readdir(dir);
        if (!e) { ok=!errno && send_all(data,s->block,used); break; }
        const char *name=e->d_name;
        if (!strcmp(name,".") || !strcmp(name,"..")) continue;
        if (!component(name,strlen(name))) continue;
        int len;
        if (names) len=snprintf(s->response,LINE,"%s\r\n",name);
        else {
            struct stat st;
            if (snprintf(s->leaf,PATH_BYTES,"%s/%s",s->path,name)>=PATH_BYTES) continue;
            if (stat(s->leaf,&st)) break;
            len=describe(s->response,LINE,&st,name,machine);
        }
        if (len<=0 || len>=LINE) break;
        if (used+len>BLOCK) {
            if (!send_all(data,s->block,used)) break;
            used=0;
            activity(s,c);
        }
        memcpy(s->block+used,s->response,len);
        used+=len;
    }
    return closedir(dir)==0 && ok;
}

static bool retrieve(server_t *s,client_t *c,sock_t data,long offset)
{
    FILE *in=fopen(s->path,"rb");
    if (!in) return false;
    bool ok=false;
    if (!offset || !fseek(in,offset,SEEK_SET)) {
        while (s->host->running()) {
            size_t n=fread(s->block,1,BLOCK,in);
            if (!n) { ok=feof(in) && !ferror(in); break; }
            if (!send_all(data,s->block,n)) break;
            s->host->view.sent+=n;
            activity(s,c);
        }
    }
    return fclose(in)==0 && ok;
}

// All changes are serialized. Stage uploads on the same volume, even when a
// client requests a restart, and never truncate the destination on a reset.
static bool vacant(const char *name)
{
    struct stat st;
    return stat(name,&st)!=0 && errno==ENOENT;
}

static bool stage_names(server_t *s)
{
    for (int i=0;i<32;i++) {
        unsigned key=++s->serial;
        snprintf(s->temp,PATH_BYTES,"%s/F%07X.TMP",s->host->root,key&0x0fffffff);
        snprintf(s->backup,PATH_BYTES,"%s/F%07X.BAK",s->host->root,key&0x0fffffff);
        if (strcasecmp(s->temp,s->path) && strcasecmp(s->backup,s->path) &&
            vacant(s->temp) && vacant(s->backup)) return true;
    }
    return false;
}

static bool prefix(server_t *s,client_t *c,FILE *out,long offset)
{
    if (!offset) return true;
    FILE *in=fopen(s->path,"rb");
    if (!in) return false;
    while (offset>0 && s->host->running()) {
        size_t n=offset>BLOCK ? BLOCK : (size_t)offset;
        if (fread(s->block,1,n,in)!=n || fwrite(s->block,1,n,out)!=n) break;
        offset-=n;
        activity(s,c);
    }
    return fclose(in)==0 && !offset;
}

static bool store(server_t *s,client_t *c,sock_t data,long offset,bool exists)
{
    if (!stage_names(s)) return false;
    int fd=open(s->temp,O_CREAT|O_EXCL|O_WRONLY|O_BINARY,0666);
    if (fd<0) return false;
    FILE *out=fdopen(fd,"wb");
    if (!out) { close(fd); unlink(s->temp); return false; }
    bool ok=false;
    if (prefix(s,c,out,offset)) {
        uint32_t last=s->host->clock_ms();
        while (s->host->running() && s->host->clock_ms()-last<20000) {
            int ready=readable(data,150);
            if (ready<0) break;
            if (!ready) continue;
            int n=recv(data,s->block,BLOCK,0);
            if (!n) { ok=true; break; }
            if (n<0 || fwrite(s->block,1,n,out)!=(size_t)n) break;
            s->host->view.received+=n;
            activity(s,c);
            last=s->active;
        }
    }
    if (fflush(out) || sync_fd(fd)) ok=false;
    if (fclose(out)) ok=false;
    if (readable(c->ctrl,0)>0) {
        char pending[5];
        int n=recv(c->ctrl,pending,sizeof pending,MSG_PEEK);
        if (n<=0 || (n>=4 && !strncasecmp(pending,"ABOR",4))) ok=false;
    }
    if (!ok || !s->host->running() || (exists && rename(s->path,s->backup))) {
        unlink(s->temp);
        return false;
    }
    if (rename(s->temp,s->path)) {
        if (exists) rename(s->backup,s->path);
        unlink(s->temp);
        return false;
    }
    if (exists) unlink(s->backup);
    return true;
}

static bool transfer(server_t *s,client_t *c,const char *cmd,const char *arg)
{
    long offset=c->restart;
    c->restart=0;
    if (c->passive==INVALID_SOCKET) return reply(s,c,"425 Use EPSV or PASV first");
    bool put=!strcmp(cmd,"STOR"),get=!strcmp(cmd,"RETR");
    if (!strcmp(cmd,"LIST") && *arg=='-') {
        arg+=strcspn(arg," ");
        while (*arg==' ') ++arg;
    }
    struct stat st;
    bool valid=resolve(s,c,arg,put);
    bool exists=false;
    if (valid && (put || get)) {
        exists=!stat(s->path,&st);
        valid=exists ? S_ISREG(st.st_mode) && offset<=st.st_size : put && !offset && errno==ENOENT;
    } else if (valid) valid=directory(s,&st);
    if (!valid) {
        release(&c->passive);
        return reply(s,c,"550 Invalid path, type or offset");
    }
    if (!reply(s,c,"150 Opening data connection")) return false;
    sock_t data=data_connection(s,c);
    release(&c->passive);
    if (data==INVALID_SOCKET) return reply(s,c,"425 Data connection failed");
    bool ok=put ? store(s,c,data,offset,exists) : get ? retrieve(s,c,data,offset) :
        list(s,c,data,!strcmp(cmd,"MLSD"),!strcmp(cmd,"NLST"));
    if (!put) shutdown(data,1);
    release(&data);
    return reply(s,c,ok ? "226 Transfer complete" : "426 Transfer failed");
}

static bool login(server_t *s,client_t *c,const char *password)
{
    ftp_host_t *h=s->host;
    if (!c->user || strcmp(password,h->view.code) || (s->peer && s->peer!=c->ip)) {
        ++s->attempts;
        c->user=c->logged=false;
        return reply(s,c,"530 Login incorrect");
    }
    if (!s->peer) {
        inet_ntop(AF_INET,&c->ip,h->view.peer,sizeof h->view.peer);
        h->view.phase=SHARE_PAIR;
        if (!h->confirm(&h->view)) {
            s->denied=true;
            reply(s,c,"530 Access denied");
            return false;
        }
        s->peer=c->ip;
        h->view.phase=SHARE_ONLINE;
        h->publish(&h->view);
    }
    c->logged=true;
    activity(s,c);
    return reply(s,c,"230 Access granted");
}

static bool command(server_t *s,client_t *c)
{
    char *cmd=c->line,*arg=cmd+strcspn(cmd," ");
    if (*arg) *arg++=0;
    for (char *p=cmd;*p;p++) *p=(char)toupper((unsigned char)*p);
    bool pending=c->renaming;
    c->renaming=false;
    if (!strcmp(cmd,"QUIT")) { reply(s,c,"221 Goodbye"); return false; }
    if (!strcmp(cmd,"USER")) {
        c->logged=false;
        c->user=!strcmp(arg,"mlx");
        return reply(s,c,"331 Password required");
    }
    if (!strcmp(cmd,"PASS")) return login(s,c,arg);
    if (!strcmp(cmd,"AUTH")) return reply(s,c,"502 Plain FTP only");
    if (!strcmp(cmd,"FEAT"))
        return reply(s,c,"211-Features\r\n UTF8\r\n EPSV\r\n PASV\r\n SIZE\r\n MDTM\r\n REST STREAM\r\n MLST type*;size*;modify*;\r\n211 End");
    if (!strcmp(cmd,"SYST")) return reply(s,c,"215 UNIX Type: L8");
    if (!strcmp(cmd,"OPTS") && (!strcasecmp(arg,"UTF8 ON") || !strncasecmp(arg,"MLST ",5)))
        return reply(s,c,"200 OK");
    if (!c->logged || s->peer!=c->ip) return reply(s,c,"530 Log in first");
    if (!strcmp(cmd,"NOOP")) return reply(s,c,"200 OK");
    if (!strcmp(cmd,"PORT") || !strcmp(cmd,"EPRT") || !strcmp(cmd,"SITE"))
        return reply(s,c,"502 Unsupported command");
    activity(s,c);
    if (!strcmp(cmd,"TYPE") || !strcmp(cmd,"MODE") || !strcmp(cmd,"STRU"))
        return reply(s,c,"200 OK");
    if (!strcmp(cmd,"ABOR")) { release(&c->passive); c->restart=0; return reply(s,c,"226 Aborted"); }
    if (!strcmp(cmd,"PWD") || !strcmp(cmd,"XPWD")) return reply(s,c,"257 \"%s\"",c->cwd);
    if (!strcmp(cmd,"EPSV") || !strcmp(cmd,"PASV")) return passive(s,c,cmd[0]=='E');
    if (!strcmp(cmd,"LIST") || !strcmp(cmd,"NLST") || !strcmp(cmd,"MLSD") ||
        !strcmp(cmd,"RETR") || !strcmp(cmd,"STOR")) return transfer(s,c,cmd,arg);
    if (!strcmp(cmd,"REST")) {
        c->restart=0;
        errno=0;
        long n=strtol(arg,NULL,10);
        if (errno || !*arg || arg[strspn(arg,"0123456789")]) return reply(s,c,"501 Invalid offset");
        c->restart=n;
        return reply(s,c,"350 Restart accepted");
    }
    struct stat st;
    if (!strcmp(cmd,"CDUP")) arg=!strcmp(c->cwd,"/") ? "/" : "..";
    bool change=!strcmp(cmd,"CWD") || !strcmp(cmd,"CDUP");
    bool facts=!strcmp(cmd,"MLST");
    if (!resolve(s,c,arg,!change && !facts)) return reply(s,c,"550 Invalid path");
    if (change) {
        if (directory(s,&st)) {
            strcpy(c->cwd,visible(s));
            return reply(s,c,"250 Directory changed");
        }
    } else if (!strcmp(cmd,"MKD")) {
        if (!make_dir(s->path)) return reply(s,c,"257 \"%s\" created",visible(s));
    } else if (!strcmp(cmd,"RNTO")) {
        if (!pending) return reply(s,c,"503 Send RNFR first");
        if (vacant(s->path) && !rename(c->from,s->path)) return reply(s,c,"250 Renamed");
    } else if (facts) {
        if (directory(s,&st) || !stat(s->path,&st)) {
            int n=describe(s->block,BLOCK,&st,visible(s),true);
            if (n>0 && n<BLOCK) return reply(s,c,"250-Listing\r\n %s250 End",s->block);
        }
    } else if (!stat(s->path,&st)) {
        if (!strcmp(cmd,"RNFR")) {
            c->renaming=true;
            strcpy(c->from,s->path);
            return reply(s,c,"350 Send RNTO");
        }
        if (!strcmp(cmd,"DELE") && S_ISREG(st.st_mode) && !unlink(s->path)) return reply(s,c,"250 Deleted");
        if (!strcmp(cmd,"RMD") && S_ISDIR(st.st_mode) && !rmdir(s->path)) return reply(s,c,"250 Removed");
        if (!strcmp(cmd,"SIZE") && S_ISREG(st.st_mode)) return reply(s,c,"213 %llu",(unsigned long long)st.st_size);
        if (!strcmp(cmd,"MDTM")) {
            char date[32];
            if (stamp(date,sizeof date,&st,true)) return reply(s,c,"213 %s",date);
        }
    }
    return reply(s,c,"550 Unavailable or unsupported");
}

static void consume(server_t *s,client_t *c)
{
    char buf[512];
    int n=recv(c->ctrl,buf,sizeof buf,0);
    if (n<=0) { disconnect(c); return; }
    for (int i=0;i<n && s->attempts<5 && !s->denied;i++) {
        if (buf[i]!='\n') {
            if (!buf[i] || c->length>=LINE-1) c->bad_line=true;
            else c->line[c->length++]=buf[i];
            continue;
        }
        if (c->length && c->line[c->length-1]=='\r') --c->length;
        c->line[c->length]=0;
        bool ok=c->bad_line ? reply(s,c,"500 Malformed command") : command(s,c);
        memset(c->line,0,sizeof c->line);
        c->length=0;
        c->bad_line=false;
        if (!ok) { disconnect(c); return; }
        if (!s->host->running()) break;
    }
}

static void accept_client(server_t *s,sock_t listener_fd)
{
    struct sockaddr_in addr;
    socklen_t len=sizeof addr;
    sock_t fd=accept(listener_fd,(struct sockaddr *)&addr,&len);
    if (fd==INVALID_SOCKET) return;
    uint32_t ip=addr.sin_addr.s_addr;
    if (((ip^s->host->ip)&s->host->mask)==0 && (!s->peer || ip==s->peer)) {
        for (int i=0;i<CLIENTS;i++) {
            client_t *c=s->clients+i;
            if (c->ctrl!=INVALID_SOCKET) continue;
            timeout(fd);
            c->ctrl=fd;
            c->ip=ip;
            c->activity=s->host->clock_ms();
            strcpy(c->cwd,"/");
            if (!reply(s,c,"220 MLX90642 FTP ready")) disconnect(c);
            return;
        }
    }
    close_socket(fd);
}

ftp_result_t ftp_serve(ftp_host_t *h)
{
    if (strlen(h->root)>PATH_BYTES-24 || !h->mask || !h->ip) return FTP_FAILED;
    server_t *s=allocate(sizeof *s);
    if (!s) return FTP_FAILED;
    s->host=h;
    for (int i=0;i<CLIENTS;i++) s->clients[i].ctrl=s->clients[i].passive=INVALID_SOCKET;
    sock_t fd=listener(h->ip,h->port);
    if (fd==INVALID_SOCKET) { free(s); return FTP_FAILED; }
    s->active=s->serial=h->clock_ms();
    h->view.phase=SHARE_LISTEN;
    h->publish(&h->view);
    ftp_result_t result=FTP_CLOSED;
    while (h->running()) {
        unsigned now=h->clock_ms();
        if (s->attempts>=5) { result=FTP_LOCKED; break; }
        if (s->denied) { result=FTP_DENIED; break; }
        if (now-s->active>=(s->peer ? IDLE_MS : LOGIN_MS)) { result=FTP_TIMEOUT; break; }
        fd_set set;
        FD_ZERO(&set);
        FD_SET(fd,&set);
        sock_t top=fd;
        for (int i=0;i<CLIENTS;i++) {
            client_t *c=s->clients+i;
            if (c->ctrl==INVALID_SOCKET) continue;
            if ((!c->logged && now-c->activity>=30000) || (s->peer && c->ip!=s->peer)) {
                disconnect(c);
                continue;
            }
            FD_SET(c->ctrl,&set);
            if (c->ctrl>top) top=c->ctrl;
        }
        struct timeval wait={.tv_usec=150000};
        int rc=select((int)top+1,&set,NULL,NULL,&wait);
        if (rc<0) { result=FTP_FAILED; break; }
        if (!rc || !h->running()) continue;
        for (int i=0;i<CLIENTS && s->attempts<5 && !s->denied;i++) {
            client_t *c=s->clients+i;
            if (c->ctrl!=INVALID_SOCKET && FD_ISSET(c->ctrl,&set)) consume(s,c);
        }
        if (FD_ISSET(fd,&set)) accept_client(s,fd);
    }
    for (int i=0;i<CLIENTS;i++) disconnect(s->clients+i);
    release(&fd);
    free(s);
    return result;
}
