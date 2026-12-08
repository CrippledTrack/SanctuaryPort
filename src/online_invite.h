/* Game invitations on a private server: what the master pushes, and what the game is told.
 * Pure functions only (tests/test_online_invite.c); runtime_online.c does the talking.
 * Everything here comes from the network, so every length is checked and every id that goes
 * into a URL path or the game's memory is held to a small character set. */
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define INVITE_SESSION_SIZE 45    /* OrbisNpSessionId.data */
#define INVITE_ID_SIZE 60         /* OrbisNpInvitationId.data */
#define INVITE_NAME_SIZE 16       /* OrbisNpOnlineId.data */
#define INVITE_EVENT_PARAM_SIZE 176 /* OrbisNpSessionInvitationEventParam */
#define INVITE_EVENT_TYPE 0x10000002 /* ORBIS_SYSTEM_SERVICE_EVENT_SESSION_INVITATION */

typedef struct {
    char invitation[INVITE_ID_SIZE+1], session[INVITE_SESSION_SIZE+1], from[INVITE_NAME_SIZE+1];
    uint64_t from_account;
    int64_t valid_until; /* ms since 1970; 0: no limit given */
} OnlineInvite;

static inline size_t invite_len(const char *text, size_t max) { size_t n=0; while (n<max && text[n]) ++n; return n; }

/* 1..max characters of letters, digits, '-' and '_'. */
static inline int invite_id_ok(const char *text, size_t size, size_t max) {
    if (!size || size>max) return 0;
    for (size_t i=0;i<size;++i) {
        const char c=text[i];
        if (!((c>='a' && c<='z') || (c>='A' && c<='Z') || (c>='0' && c<='9') || c=='-' || c=='_')) return 0;
    }
    return 1;
}

typedef struct { const uint8_t *p, *end; int bad; } InviteReader;
static inline uint32_t invite_u32(InviteReader *r) {
    uint32_t v=0;
    if (r->bad || r->end-r->p<4) { r->bad=1; return 0; }
    for (int i=3;i>=0;--i) v=v<<8|r->p[i];
    r->p+=4;
    return v;
}
static inline uint64_t invite_u64(InviteReader *r) {
    const uint64_t low=invite_u32(r), high=invite_u32(r);
    return high<<32|low;
}
/* A length-prefixed string, left in place: its start and size. */
static inline const char *invite_text(InviteReader *r, size_t *size) {
    const uint32_t n=invite_u32(r);
    if (r->bad || (size_t)(r->end-r->p)<n) { r->bad=1; *size=0; return ""; }
    const char *text=(const char *)r->p;
    r->p+=n; *size=n;
    return text;
}
static inline int invite_is(const char *text, size_t size, const char *want) {
    return size==strlen(want) && !memcmp(text,want,size);
}

/* The master's notification 17: service, 0, type, JSON, from name, to name, extra count, extra
 * key/value pairs, from account, to account (strings u32-length-prefixed, little-endian).
 * 1: an invitation, filled in; 0: another notification; -1: malformed. */
static inline int invite_parse(const uint8_t *body, size_t size, OnlineInvite *out) {
    InviteReader r={body,body+size,0};
    size_t n, from_n, json_n, to_n;
    memset(out,0,sizeof(*out));
    const char *service=invite_text(&r,&n);
    if (r.bad) return -1;
    if (!invite_is(service,n,"sessionInvitation")) return 0;
    (void)invite_u32(&r);
    const char *type=invite_text(&r,&n);
    (void)invite_text(&r,&json_n);
    const char *from=invite_text(&r,&from_n);
    (void)invite_text(&r,&to_n);
    const uint32_t extras=invite_u32(&r);
    if (r.bad || !invite_is(type,n,"np:service:invitation") || extras>32) return -1;
    if (!invite_id_ok(from,from_n,INVITE_NAME_SIZE)) return -1;
    memcpy(out->from,from,from_n);
    for (uint32_t i=0;i<extras;++i) {
        size_t key_n, value_n;
        const char *key=invite_text(&r,&key_n), *value=invite_text(&r,&value_n);
        if (r.bad) return -1;
        if (invite_is(key,key_n,"sessionId")) {
            if (!invite_id_ok(value,value_n,INVITE_SESSION_SIZE)) return -1;
            memcpy(out->session,value,value_n); out->session[value_n]=0;
        } else if (invite_is(key,key_n,"invitationId")) {
            if (!invite_id_ok(value,value_n,INVITE_ID_SIZE)) return -1;
            memcpy(out->invitation,value,value_n); out->invitation[value_n]=0;
        } else if (invite_is(key,key_n,"validUntil")) {
            int64_t v=0;
            for (size_t k=0;k<value_n;++k) {
                if (value[k]<'0' || value[k]>'9' || v>(INT64_MAX-9)/10) return -1;
                v=v*10+(value[k]-'0');
            }
            out->valid_until=v;
        }
    }
    out->from_account=invite_u64(&r);
    (void)invite_u64(&r); /* to account */
    if (r.bad || !out->session[0] || !out->invitation[0]) return -1;
    return 1;
}

/* OrbisNpSessionInvitationEventParam, the SESSION_INVITATION event's parameter: sessionId @0,
 * invitationId @48, flag @112, onlineId @120, userId @140, referralOnlineId @144,
 * referralAccountId @168. `me` is the accepting player's online name. */
static inline void invite_event_param(const OnlineInvite *in, const char *me, int32_t user,
                                      uint8_t out[INVITE_EVENT_PARAM_SIZE]) {
    const int32_t flag=1; /* ORBIS_NP_SESSION_INVITATION_EVENT_FLAG_INVITATION */
    memset(out,0,INVITE_EVENT_PARAM_SIZE);
    memcpy(out,in->session,invite_len(in->session,INVITE_SESSION_SIZE));
    memcpy(out+48,in->invitation,invite_len(in->invitation,INVITE_ID_SIZE));
    memcpy(out+112,&flag,4);
    memcpy(out+120,me,invite_len(me,INVITE_NAME_SIZE));
    memcpy(out+140,&user,4);
    memcpy(out+144,in->from,invite_len(in->from,INVITE_NAME_SIZE));
    memcpy(out+168,&in->from_account,8);
}

/* memmem, which Windows lacks. */
static inline const char *invite_find(const char *p, const char *end, const char *what, size_t n) {
    for (;(size_t)(end-p)>=n;++p) if (!memcmp(p,what,n)) return p;
    return NULL;
}

/* The players in a friendList reply: each "accountId":"digits" with the "onlineId":"name" that
 * follows it (the server writes user objects with sorted keys). A quoted key cannot appear
 * inside a JSON string, where its quotes would be escaped. Returns how many were kept. */
static inline int invite_friends(const char *json, size_t size, uint64_t *accounts,
                                 char (*names)[INVITE_NAME_SIZE+1], int max) {
    static const char account_key[]="\"accountId\":\"", name_key[]="\"onlineId\":\"";
    const char *p=json, *end=json+size;
    int n=0;
    while (n<max) {
        const char *a=invite_find(p,end,account_key,sizeof(account_key)-1);
        if (!a) break;
        a+=sizeof(account_key)-1;
        uint64_t account=0; const char *q=a;
        while (q<end && *q>='0' && *q<='9' && account<=(UINT64_MAX-9)/10) account=account*10+(uint64_t)(*q++-'0');
        p=q;
        if (q==a || q>=end || *q!='"' || !account) continue;
        const char *b=invite_find(q,end,name_key,sizeof(name_key)-1);
        if (!b) break;
        b+=sizeof(name_key)-1;
        const char *close=memchr(b,'"',(size_t)(end-b));
        if (!close) break;
        const size_t name_n=(size_t)(close-b);
        const char *next=invite_find(q,end,account_key,sizeof(account_key)-1);
        if (next && next<b) continue; /* that account had no name of its own */
        p=close;
        if (!invite_id_ok(b,name_n,INVITE_NAME_SIZE)) continue;
        accounts[n]=account;
        memcpy(names[n],b,name_n); names[n][name_n]=0;
        ++n;
    }
    return n;
}
