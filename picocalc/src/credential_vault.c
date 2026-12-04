#ifdef PICO_CYW43_SUPPORTED
#include "credential_vault.h"
#include "core1.h"
#include "hardware/flash.h"
#include "hardware/watchdog.h"
#include "hardware/regs/addressmap.h"
#include "pico/flash.h"
#include "pico/rand.h"
#include "pico/platform.h"
#include "mbedtls/gcm.h"
#include "mbedtls/platform_util.h"
#include <string.h>
#include <stdint.h>
#include <stdio.h>
#include "syscall.h"
static void vault_diag(const char *s) { sys_print(s); sys_putchar(10); }

#define KEY_OFFSET  0x3fd000u
#define SLOT0       0x3fe000u
#define SLOT1       0x3ff000u
#define CAPACITY    448u
#define RECORD_SIZE 512u
extern char __flash_binary_end;
static const uint8_t key_magic[8] = {'P','O','S','K','E','Y',1,0};
static const uint8_t rec_magic[8] = {'P','O','S','V','L','T',1,0};
static uint8_t page[RECORD_SIZE] __attribute__((aligned(4)));
static bool safe(void) {
    return get_core_num() == 0 && !core1_is_running() &&
           (uintptr_t)&__flash_binary_end <= XIP_BASE + KEY_OFFSET;
}
static const uint8_t *at(uint32_t off) { return (const uint8_t *)(XIP_BASE + off); }
static bool erased(uint32_t off) {
    for (unsigned i=0; i<FLASH_SECTOR_SIZE; ++i) if (at(off)[i]!=255) return false;
    return true;
}
static void random_bytes(uint8_t *p, size_t n) {
    while (n) {
        rng_128_t r; get_rand_128(&r);
        size_t k=n<sizeof r?n:sizeof r; memcpy(p,&r,k);
        mbedtls_platform_zeroize(&r,sizeof r); p+=k; n-=k;
    }
}
struct flash_op { uint32_t off; size_t len; };
static void __not_in_flash_func(write_sector)(void *v) {
    struct flash_op *o=v;
    flash_range_erase(o->off, FLASH_SECTOR_SIZE);
    if (o->len) flash_range_program(o->off,page,o->len);
}
static bool write_checked(uint32_t off, size_t len) {
    if (!safe()) { vault_diag("VAULT: unsafe write context"); return false; }
    struct flash_op o={off,len};
    watchdog_update();
    int rc=flash_safe_execute(write_sector,&o,1000);
    if (rc) { vault_diag("VAULT: flash safe execute failed"); return false; }
    bool ok=len ? memcmp(at(off),page,len)==0 : erased(off);
    if(!ok) vault_diag("VAULT: flash verification failed");
    return ok;
}
static int read_key(uint8_t key[32], bool create) {
    if (!safe()) return -1;
    if (!memcmp(at(KEY_OFFSET),key_magic,8)) {
        memcpy(key,at(KEY_OFFSET)+8,32);
        for (unsigned i=0;i<32;i++) if ((uint8_t)(key[i]^at(KEY_OFFSET)[40+i])!=255) return -1;
        return 0;
    }
    if (!erased(KEY_OFFSET)) { vault_diag("VAULT: key sector not blank or invalid"); return -1; }
    if (!create) return 1;
    if (!erased(SLOT0)||!erased(SLOT1)) { vault_diag("VAULT: data sectors not blank"); return -1; }
    random_bytes(key,32);
    memset(page,255,sizeof page); memcpy(page,key_magic,8); memcpy(page+8,key,32);
    for (unsigned i=0;i<32;i++) page[40+i]=(uint8_t)~key[i];
    bool ok=write_checked(KEY_OFFSET,FLASH_PAGE_SIZE);
    mbedtls_platform_zeroize(page,sizeof page);
    return ok?0:-1;
}
static uint32_t get32(const uint8_t *p) {
    return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;
}
static void put32(uint8_t *p,uint32_t v) {
    for(unsigned i=0;i<4;i++) p[i]=(uint8_t)(v>>(8*i));
}
static bool decode(uint32_t off,const uint8_t key[32],void *out,size_t len,uint32_t *seq) {
    const uint8_t *r=at(off);
    if(memcmp(r,rec_magic,8)||get32(r+12)!=len||!get32(r+8)) return false;
    mbedtls_gcm_context g; mbedtls_gcm_init(&g);
    int rc=mbedtls_gcm_setkey(&g,MBEDTLS_CIPHER_ID_AES,key,256);
    if(!rc) rc=mbedtls_gcm_auth_decrypt(&g,len,r+16,12,r,16,r+28,16,r+44,out);
    mbedtls_gcm_free(&g);
    if(!rc) *seq=get32(r+8);
    return rc==0;
}
static int latest(const uint8_t key[32],void *data,size_t len,uint32_t *seq) {
    uint8_t tmp[CAPACITY]; uint32_t a=0,b=0;
    bool va=decode(SLOT0,key,data,len,&a), vb=decode(SLOT1,key,tmp,len,&b);
    int slot=-1;
    if(vb&&(!va||b>a)){memcpy(data,tmp,len);*seq=b;slot=1;}
    else if(va){*seq=a;slot=0;}
    mbedtls_platform_zeroize(tmp,sizeof tmp);
    if(slot<0) mbedtls_platform_zeroize(data,len);
    return slot;
}
int credential_vault_load(void *data,size_t len) {
    if(!data||!len||len>CAPACITY||!safe()) return -1;
    uint8_t key[32]; uint32_t seq=0;
    int rc=read_key(key,false);
    if(!rc) rc=latest(key,data,len,&seq)<0 ? (erased(SLOT0)&&erased(SLOT1)?1:-1):0;
    else if(rc==1 && (!erased(SLOT0)||!erased(SLOT1))) rc=-1;
    mbedtls_platform_zeroize(key,sizeof key);
    return rc;
}
bool credential_vault_save(const void *data,size_t len) {
    if(!data||!len||len>CAPACITY||!safe()) { vault_diag("VAULT: invalid save context"); return false; }
    uint8_t key[32],tmp[CAPACITY]; uint32_t seq=0,verify=0; bool ok=false;
    if(read_key(key,true)) { vault_diag("VAULT: key unavailable"); goto done; }
    int slot=latest(key,tmp,len,&seq);
    if(slot<0&&(!erased(SLOT0)||!erased(SLOT1))) { vault_diag("VAULT: invalid slots"); goto done; }
    if(seq==UINT32_MAX) goto done;
    uint32_t dest=slot==0?SLOT1:SLOT0;
    memset(page,255,sizeof page); memcpy(page,rec_magic,8); put32(page+8,seq+1); put32(page+12,(uint32_t)len);
    random_bytes(page+16,12);
    mbedtls_gcm_context g; mbedtls_gcm_init(&g);
    int rc=mbedtls_gcm_setkey(&g,MBEDTLS_CIPHER_ID_AES,key,256);
    if(!rc) rc=mbedtls_gcm_crypt_and_tag(&g,MBEDTLS_GCM_ENCRYPT,len,page+16,12,page,16,data,page+44,16,page+28);
    mbedtls_gcm_free(&g);
    if(rc) vault_diag("VAULT: encryption failed");
    ok=!rc&&write_checked(dest,sizeof page)&&decode(dest,key,tmp,len,&verify)&&verify==seq+1&&!memcmp(tmp,data,len);
done:
    mbedtls_platform_zeroize(key,sizeof key); mbedtls_platform_zeroize(tmp,sizeof tmp);
    mbedtls_platform_zeroize(page,sizeof page); if(!ok) vault_diag("VAULT: save did not verify"); return ok;
}
bool credential_vault_reset(void) {
    if(!safe()) return false;
    /* Erase key first: old ciphertext becomes unusable. */
    return write_checked(KEY_OFFSET,0)&&write_checked(SLOT0,0)&&write_checked(SLOT1,0);
}
#endif
