#include "rd_manifest.h"
#include "cJSON.h"
#include "mbedtls/base64.h"
#include "monocypher-ed25519.h"
#include <stdlib.h>
#include <string.h>

bool rd_version_build(const char *version,uint32_t *build)
{
    uint32_t value=0;
    for (unsigned part=0;part<3;++part) {
        const char *first=version;
        unsigned component=0;
        while (*version>='0' && *version<='9' && version-first<3)
            component=10*component+(unsigned)(*version++-'0');
        if (version==first || (*first=='0' && version-first>1) || *version!=(part==2 ? 0 : '.'))
            return false;
        value=value*1000+component;
        if (part!=2) ++version;
    }
    *build=value;
    return true;
}

static const char *string_field(const cJSON *object,const char *name)
{
    return cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(object,name));
}

static bool integer_field(const cJSON *object,const char *name,uint32_t maximum,uint32_t *out)
{
    const cJSON *field=cJSON_GetObjectItemCaseSensitive(object,name);
    if (!cJSON_IsNumber(field) || !(field->valuedouble>=0 && field->valuedouble<=maximum))
        return false;
    *out=(uint32_t)field->valuedouble;
    return *out==field->valuedouble;
}

static int hex(char c)
{
    if (c>='0' && c<='9') return c-'0';
    if (c>='a' && c<='f') return c-'a'+10;
    return -1;
}

static bool fields(const cJSON *object,rd_release_t *release)
{
    const char *project=string_field(object,"project"), *target=string_field(object,"target");
    const char *tag=string_field(object,"tag"), *sha=string_field(object,"sha256");
    uint32_t schema, build, size, from_tag;
    if (!project || strcmp(project,RD_PROJECT) || !target || strcmp(target,RD_TARGET) ||
        !integer_field(object,"schema",1,&schema) || schema!=1 ||
        !tag || *tag!='v' || !rd_version_build(tag+1,&from_tag) ||
        !integer_field(object,"build",999999999,&build) || build!=from_tag ||
        !integer_field(object,"size",RD_SLOT_SIZE,&size) || size<288 ||
        !sha || strlen(sha)!=64) return false;

    for (size_t i=0;i<32;++i) {
        int high=hex(sha[i*2]), low=hex(sha[i*2+1]);
        if (high<0 || low<0) return false;
        release->sha256[i]=(uint8_t)(high*16+low);
    }
    release->build=build;
    release->size=size;
    strcpy(release->version,tag+1); // rd_version_build limits this to eleven characters.
    const char *notes=string_field(object,"notes");
    size_t length=notes ? strlen(notes) : 0;
    if (length>=sizeof release->notes) {
        length=sizeof release->notes-4;
        while (length && ((uint8_t)notes[length]&0xc0)==0x80) --length;
    }
    for (size_t i=0;i<length;++i) {
        unsigned char c=notes[i];
        release->notes[i]=c<32 && c!='\n' ? ' ' : (char)c;
    }
    if (notes && notes[length]) {
        memcpy(release->notes+length,"...",3);
        length+=3;
    }
    release->notes[length]=0;
    return true;
}

bool rd_manifest(const char *envelope,size_t size,const uint8_t public_key[32],rd_release_t *release)
{
    if (!size || size>RD_ENVELOPE_MAX || memchr(envelope,0,size)) return false;
    // The HTTP caller supplies the terminating byte outside the response body.
    cJSON *outer=cJSON_ParseWithLengthOpts(envelope,size+1,NULL,true);
    const char *message=string_field(outer,"manifest"), *encoded=string_field(outer,"signature");
    uint8_t signature[64];
    size_t sig_size, clear_size;
    bool ok=false;
    if (message && encoded &&
        mbedtls_base64_decode(signature,sizeof signature,&sig_size,(const uint8_t *)encoded,strlen(encoded))==0 &&
        sig_size==sizeof signature) {
        size_t length=strlen(message);
        size_t capacity=length/4*3+1;
        uint8_t *clear=capacity<=RD_MANIFEST_MAX+3 ? malloc(capacity) : NULL;
        if (clear && mbedtls_base64_decode(clear,capacity-1,&clear_size,(const uint8_t *)message,length)==0 &&
            clear_size && clear_size<=RD_MANIFEST_MAX && !memchr(clear,0,clear_size) &&
            crypto_ed25519_check(signature,public_key,clear,clear_size)==0) {
            clear[clear_size]=0;
            cJSON *manifest=cJSON_ParseWithLengthOpts((const char *)clear,clear_size+1,NULL,true);
            ok=fields(manifest,release);
            cJSON_Delete(manifest);
        }
        free(clear);
    }
    cJSON_Delete(outer);
    return ok;
}
