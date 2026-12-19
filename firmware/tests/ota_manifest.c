#include "rd_manifest.h"
#include "mbedtls/base64.h"
#include "monocypher-ed25519.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void envelope(char *out,size_t capacity,const char *message,const uint8_t key[64],bool change_signature)
{
    uint8_t signature[64], encoded[1024], signed_text[100];
    size_t size=strlen(message), length;
    crypto_ed25519_sign(signature,key,(const uint8_t *)message,size);
    if (change_signature) signature[10]^=1;
    assert(mbedtls_base64_encode(encoded,sizeof encoded,&length,(const uint8_t *)message,size)==0);
    assert(mbedtls_base64_encode(signed_text,sizeof signed_text,&length,signature,sizeof signature)==0);
    int written=snprintf(out,capacity,"{\"manifest\":\"%s\",\"signature\":\"%s\"}",encoded,signed_text);
    assert(written>0 && (size_t)written<capacity);
}

int main(void)
{
    uint8_t seed[32]={1,2,3}, public[32], secret[64];
    crypto_ed25519_key_pair(secret,public,seed);
    char json[640], response[1280];
    rd_release_t offer={0};
    uint32_t build;
    assert(rd_version_build("0.5.0",&build) && build==5000);
    assert(rd_version_build("999.999.999",&build) && build==999999999);
    assert(!rd_version_build("00.5.1",&build));
    assert(!rd_version_build("0.5.1-alpha1",&build));
    assert(!rd_version_build("0.5.1000",&build));
    const char *const pattern="{ \"schema\": %d, \"project\": \"%s\", \"target\": \"%s\", "
        "\"tag\": \"%s\", \"build\": %u, \"size\": %u, \"sha256\": \"%s\", \"notes\": \"a\\nb\" }";
    const char *const sha="000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f";
    snprintf(json,sizeof json,pattern,1,RD_PROJECT,RD_TARGET,"v0.5.1",5001u,312000u,sha);
    envelope(response,sizeof response,json,secret,false);
    assert(rd_manifest(response,strlen(response),public,&offer));
    assert(offer.build==5001 && offer.size==312000 && !strcmp(offer.version,"0.5.1") && !strcmp(offer.notes,"a\nb"));
    for (unsigned i=0;i<32;++i) assert(offer.sha256[i]==i);
    public[0]^=1;
    assert(!rd_manifest(response,strlen(response),public,&offer));
    public[0]^=1;
    size_t length=strlen(response);
    response[16]=response[16]=='A' ? 'B' : 'A';
    assert(!rd_manifest(response,length,public,&offer));
    envelope(response,sizeof response,json,secret,true);
    assert(!rd_manifest(response,strlen(response),public,&offer));
    const char *invalid="{\"manifest\":\"?\",\"signature\":\"?\"}";
    assert(!rd_manifest(invalid,strlen(invalid),public,&offer));
    const struct { int schema; const char *project,*target,*tag,*sha; unsigned build,size; } bad[]={
        {2,RD_PROJECT,RD_TARGET,"v0.5.1",sha,5001,3000},
        {1,"other-project",RD_TARGET,"v0.5.1",sha,5001,3000},
        {1,RD_PROJECT,"esp32","v0.5.1",sha,5001,3000},
        {1,RD_PROJECT,RD_TARGET,"v0.5.1",sha,5002,3000},
        {1,RD_PROJECT,RD_TARGET,"0.5.1",sha,5001,3000},
        {1,RD_PROJECT,RD_TARGET,"v0.5.1",sha,5001,RD_SLOT_SIZE+1},
        {1,RD_PROJECT,RD_TARGET,"v0.5.1","0",5001,3000},
    };
    for (unsigned i=0;i<sizeof bad/sizeof *bad;++i) {
        snprintf(json,sizeof json,pattern,bad[i].schema,bad[i].project,bad[i].target,bad[i].tag,bad[i].build,bad[i].size,bad[i].sha);
        envelope(response,sizeof response,json,secret,false);
        assert(!rd_manifest(response,strlen(response),public,&offer));
    }
    puts("PASS: Ed25519 over raw bytes, signature tampering, schema, project, chip, version, digest and size");
}
