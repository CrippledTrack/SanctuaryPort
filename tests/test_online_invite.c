/* Game invitations (src/online_invite.h): the master's push, the game's event, the player list. */
#undef NDEBUG /* the checks are asserts; release builds define NDEBUG */
#include "../src/online_invite.h"
#include <assert.h>
#include <stdio.h>

static uint8_t body[1024]; static size_t used;
static void u32(uint32_t v) { for (int i=0;i<4;++i) body[used++]=(uint8_t)(v>>8*i); }
static void u64(uint64_t v) { u32((uint32_t)v); u32((uint32_t)(v>>32)); }
static void text(const char *s) { u32((uint32_t)strlen(s)); memcpy(body+used,s,strlen(s)); used+=strlen(s); }
/* As the master's webPush writes it. */
static void push(const char *service, const char *session, const char *invitation, const char *from) {
    used=0;
    text(service); u32(0); text("np:service:invitation"); text("{\"invitationId\":\"x\"}");
    text(from); text("Tester2");
    u32(3); text("sessionId"); text(session); text("invitationId"); text(invitation);
    text("validUntil"); text("1765000000000");
    u64(1234567890123ull); u64(42);
}

int main(void) {
    OnlineInvite in;
    push("sessionInvitation","00000000000000a1","i0000000000000002","Tester1");
    assert(invite_parse(body,used,&in)==1);
    assert(!strcmp(in.session,"00000000000000a1") && !strcmp(in.invitation,"i0000000000000002"));
    assert(!strcmp(in.from,"Tester1") && in.from_account==1234567890123ull && in.valid_until==1765000000000ll);
    for (size_t cut=0;cut<used;++cut) assert(invite_parse(body,cut,&in)<=0); /* every short read */

    push("friendRequest","s","i","Tester1");
    assert(invite_parse(body,used,&in)==0);                /* not ours */
    push("sessionInvitation","../../v1/users","i1","Tester1");
    assert(invite_parse(body,used,&in)==-1);               /* goes into a URL path: refused */
    push("sessionInvitation","s1","i1","Seventeen_chars_x");
    assert(invite_parse(body,used,&in)==-1);               /* longer than an online id */
    push("sessionInvitation","0123456789012345678901234567890123456789012345","i1","A1b");
    assert(invite_parse(body,used,&in)==-1);               /* 46: longer than a session id */
    used=0; text("sessionInvitation"); u32(0); text("np:service:invitation"); u32(0xffffffffu);
    assert(invite_parse(body,used,&in)==-1);               /* a length past the end */

    /* OrbisNpSessionInvitationEventParam */
    push("sessionInvitation","00000000000000a1","i0000000000000002","Tester1");
    assert(invite_parse(body,used,&in)==1);
    uint8_t param[INVITE_EVENT_PARAM_SIZE]; int32_t v; uint64_t account;
    invite_event_param(&in,"Tester2",1,param);
    assert(!strcmp((char *)param,"00000000000000a1") && !strcmp((char *)param+48,"i0000000000000002"));
    memcpy(&v,param+112,4); assert(v==1);
    assert(!strcmp((char *)param+120,"Tester2"));
    memcpy(&v,param+140,4); assert(v==1);
    assert(!strcmp((char *)param+144,"Tester1"));
    memcpy(&account,param+168,8); assert(account==1234567890123ull);
    invite_event_param(&in,"SixteenCharsName",1,param);
    assert(!memcmp(param+120,"SixteenCharsName",16) && param[136]==0);

    /* friendList, as the master writes it (keys sorted; a name in someone's text is not a player) */
    static const char list[]="{\"friendList\":[{\"aboutMe\":\"\\\"accountId\\\":\\\"9\\\"\",\"presence\":{},"
        "\"user\":{\"accountId\":\"111\",\"onlineId\":\"Tester1\"}},"
        "{\"user\":{\"accountId\":\"222\",\"onlineId\":\"Bad name\"}},"
        "{\"user\":{\"accountId\":\"333\",\"onlineId\":\"Tester3\"}}],\"size\":3}";
    uint64_t accounts[4]; char names[4][INVITE_NAME_SIZE+1];
    const int n=invite_friends(list,sizeof(list)-1,accounts,names,4);
    assert(n==2 && accounts[0]==111 && !strcmp(names[0],"Tester1") && accounts[1]==333 && !strcmp(names[1],"Tester3"));
    assert(invite_friends(list,sizeof(list)-1,accounts,names,1)==1);
    assert(invite_friends("{\"friendList\":[]}",17,accounts,names,4)==0);
    puts("online invite tests passed");
    return 0;
}
