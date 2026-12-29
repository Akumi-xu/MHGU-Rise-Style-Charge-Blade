/* GU 1.4.0. Track one PEL request without touching its data, callback or
   sounds. The weapon adapter checks the action, owner lifetime and serial. */
struct SbNativeInstance {
    Word manager, actor, serial, proof, uid, child;
};

static bool sb_native_owner(Word proof,Word actor)
{
    return proof && actor && FIELD(Word,proof,0)==base+0x1731578 &&
           FIELD(Word,proof,0x140)==actor+0xfd0;
}

static bool sb_native_child(struct SbNativeInstance *it,Word actor,Word serial,Word effect,
                            const char *path,bool accept_new)
{
    if (!effect || !actor || !it->proof || actor!=it->actor || serial!=it->serial ||
        !it->manager || it->manager!=FIELD(Word,base,0x18509e8) ||
        (it->child ? it->child!=effect : !accept_new)) return false;
    Word resource=FIELD(Word,effect,0xf4);
    if (!resource || !wire_path_matches(resource,path)) return false;
    if (FIELD(Word,it->proof,0)!=base+0x1731578 || FIELD(Word,it->proof,0x1b4)!=it->uid ||
        FIELD(Word,it->proof,0x150)!=effect || FIELD(Word,effect,0)!=base+0x17317dc) return false;
    it->child=effect;
    return true;
}
