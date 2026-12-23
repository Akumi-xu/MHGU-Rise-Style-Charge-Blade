/* Hunter's Notes has its own style cursor. Index 6 is local to the CB
 * guide and must never reach the game's six style / page lookup tables. */
enum { NOTES_CB = 9, NOTES_RISE = 6, NOTES_PAGES = 5 };
static Call notes_count_orig, notes_list_orig, notes_open_orig, notes_draw_orig;
static bool notes_ready;

static bool notes_cb_list(Word ui)
{
    Word selected = FIELD(Word,ui,92);
    return notes_ready && FIELD(uint8_t,ui,88)==2 && selected &&
        FIELD(Word,ui,96)>=3 && FIELD(uint8_t,selected,1)==NOTES_CB;
}

static Word notes_count(Word ui, Word b, Word c, Word d)
{
    Word result = notes_count_orig(ui,b,c,d);
    if (notes_cb_list(ui) && FIELD(uint8_t,ui,80)==NOTES_RISE)
        FIELD(uint8_t,ui,80) = NOTES_RISE+1;
    return result;
}

static void notes_text(Word ui, Word node, Word part, const char *text)
{
    call(0x56e808,ui,node,part,(Word)(uintptr_t)text);
}

static Word notes_list(Word ui, Word b, Word c, Word d)
{
    if (!notes_cb_list(ui) || FIELD(uint8_t,ui,80)!=NOTES_RISE+1)
        return notes_list_orig(ui,b,c,d);
    FIELD(uint8_t,ui,80) = NOTES_RISE;
    Word result = notes_list_orig(ui,b,c,d);
    FIELD(uint8_t,ui,80) = NOTES_RISE+1;
    /* Seventh visible slot in the native eight-row list. */
    Word node = 0x0f;
    call(0x54533c,FIELD(Word,ui,36),node,1,0);
    call(0x56e530,ui,node,1,1);
    call(0x56e6fc,ui,node,1,call(0x550354,1,0,0,0));
    call(0x56e538,ui,node,0xf4273,0);
    notes_text(ui,node,1,style_name);
    return result;
}

static bool notes_rise_page(Word ui)
{
    return notes_ready && FIELD(uint8_t,ui,83)==255 &&
        FIELD(uint8_t,ui,81)==NOTES_CB && FIELD(uint8_t,ui,82)==NOTES_RISE;
}

static Word notes_open(Word ui, Word cursor, Word c, Word d)
{
    if (!notes_rise_page(ui)) return notes_open_orig(ui,cursor,c,d);
    /* Reuse the Guild CB cursor and page counter, also five pages. */
    FIELD(uint8_t,ui,82) = 0;
    Word result = notes_open_orig(ui,cursor,c,d);
    FIELD(uint8_t,ui,82) = NOTES_RISE;
    return result;
}

#define NOTE_ICON(key) "<SIZE 28><COL E6E6E6FF><ICON " #key "></COL></SIZE>"
#define NOTE_X NOTE_ICON(PAD_X)
#define NOTE_A NOTE_ICON(PAD_A)
#define NOTE_B NOTE_ICON(PAD_B)
#define NOTE_R NOTE_ICON(PAD_R)
#define NOTE_ZL NOTE_ICON(PAD_ZL)
#define NOTE_ZR NOTE_ICON(PAD_ZR)
#define NOTE_DIR NOTE_ICON(ANALOG)
#define NOTE_XA NOTE_X "+" NOTE_A

static void notes_row(Word ui, unsigned row, const char *key, const char *action)
{
    static const uint8_t nodes[] = {4,7,8,9,10,11,12,13,14};
    notes_text(ui,nodes[row],2,key);
    notes_text(ui,nodes[row],3,action);
}

static void notes_commands(Word ui, unsigned page)
{
    const bool en = cb_menu_english();
    const bool zr = book_selection(0,BOOK_SPLIT) || dash_button()==HUNTER_ZR;
    unsigned n = 0;
#define ROW(key,zh,eng) notes_row(ui,n++,key,en ? eng : zh)
    switch (page) {
    case 0:
        notes_text(ui,3,2,en ? "Radiant Ascension  /  Sword" : "凌光风格　剑模式");
        ROW(NOTE_X,"连续按下使出斩击，命中积蓄剑能量","Slash repeatedly to build energy.");
        ROW(NOTE_A,"长按蓄力，剑身闪光时松开使出二连斩","Hold, then release at the flash for a double slash.");
        ROW(NOTE_XA,"突进斩","Forward Slash");
        ROW(NOTE_XA,"剑攻击后使出盾突，再按一次接大解","After a slash, Shield Thrust. Repeat for AED.");
        ROW(zr ? NOTE_ZR : NOTE_R,"防御","Guard");
        ROW(zr ? NOTE_ZR "+" NOTE_A : NOTE_R "+" NOTE_A,"黄或红时装瓶，溢出时强化为菠萝瓶","Load at yellow or red. Overflow upgrades phials.");
        ROW(zr ? NOTE_ZR "+" NOTE_X : NOTE_R "+" NOTE_X,"变形为斧","Morph to Axe");
        ROW(NOTE_DIR "+" NOTE_A,"攻击后使出移动斩（需开启移动斩）","After an attack, Sliding Slash if enabled.");
        ROW(NOTE_DIR "+" NOTE_B,"攻击后向指定方向垫步","Step after an attack.");
        break;
    case 1:
        notes_text(ui,3,2,en ? "Radiant Ascension  /  Axe" : "凌光风格　斧模式");
        ROW(NOTE_X,"上捞斩","Rising Slash");
        ROW(NOTE_A,"属性解放斩，再按一次接二解","Element Discharge. Repeat for Discharge II.");
        ROW(NOTE_XA,"高输出属性解放斩（大解），盾强化时改为超解","AED. With a charged shield, use SAED.");
        ROW(zr ? NOTE_ZR : NOTE_R,"起手按下强化盾，普通瓶25秒，菠萝瓶40秒","Charge shield on windup. Normal 25s, upgraded 40s.");
        ROW(en ? "Back+" NOTE_X : "后+" NOTE_X,"超解起手时改为大解","During SAED windup, switch to AED.");
        ROW(NOTE_A,"大解后接追加解放斩","After AED, use Follow-up Discharge.");
        ROW(NOTE_XA,"超解后再按一次，接全解放斩","After SAED, press again for Full Release.");
        ROW(NOTE_XA,"地面超解点按只补空瓶，长按装填或强化","SAED: tap loads if empty. Hold to load or upgrade.");
        ROW(zr ? NOTE_ZR : NOTE_R,"平时按下，变形为剑","Outside windup, morph to Sword.");
        break;
    case 2:
        notes_text(ui,3,2,en ? "Radiant Ascension  /  Power" : "凌光风格　强化");
        ROW(NOTE_X,"装瓶时长按蓄力，松开使出当前书的强化招式","Hold during loading, release for the equipped skill.");
        ROW(NOTE_X,"高压属性斩　盾强化时使剑也得到强化","Element Slash charges the sword with shield up.");
        ROW(NOTE_X,"高压回填斧斩　开启电锯","Condensed Spinning Slash activates the saw.");
        ROW(NOTE_X,"开锯后，斧攻击时长按可连续锯击","Hold on axe hits for extra saw strikes.");
        ROW(NOTE_A,"高压属性斩蓄力中再按一次，转入超高压","Press during Element Slash charge for Overcharge.");
        ROW(NOTE_X,"保持蓄力，松开出斩。盾强化时最多消耗五瓶","Release to strike. Charged shield uses up to 5 phials.");
        ROW(zr ? NOTE_ZR "+" NOTE_X "+" NOTE_A : NOTE_R "+" NOTE_X "+" NOTE_A,"剑斧两模式直接启动增幅，剑模式推方向跳跃","Boost in either mode. Tilt in Sword to leap.");
        ROW(zr ? NOTE_ZR "+" NOTE_A : NOTE_R "+" NOTE_A,"斧模式原地防御装瓶，不启动增幅（反击重视变形斩）","In Axe, stand still with Counter Morph to guard-load.");
        ROW(en ? "Boost" : "增幅","启动时回复30点剑能量。普通30秒，五瓶超高压60秒","Gain 30 energy. Lasts 30s, or 60s with 5 phials.");
        break;
    case 3:
        notes_text(ui,3,2,en ? "Radiant Ascension  /  Wirebug" : "凌光风格　翔虫与疾替");
        ROW(NOTE_ZL "+" NOTE_XA,"疾替　切换红书与蓝书","Switch Skill Swap between red and blue scrolls.");
        ROW(NOTE_ZL "+" NOTE_X,"拔刀时使出变形前进或空中冲刺","Drawn: Morphing Advance or Air Dash.");
        ROW(NOTE_ZL "+" NOTE_A,"拔刀时使出完全充能反击、击斧跳跃或随机应变之架势","Drawn: Counter Peak, Axe Hopper or Ready Stance.");
        ROW(NOTE_XA,"空中冲刺时，盾强化可接空中超解","With a charged shield, use SAED during Air Dash.");
        ROW(NOTE_ZL "+" NOTE_X,"收刀时向上疾翔","Sheathed: Wiredash upward.");
        ROW(NOTE_ZL "+" NOTE_A,"收刀时向前疾翔","Sheathed: Wiredash forward.");
        ROW(NOTE_ZL "+" NOTE_ZR,"收刀时朝准星疾翔","Sheathed: Wiredash toward the reticle.");
        ROW(NOTE_ZL "+" NOTE_B,"被击飞后推摇杆，向指定方向翔虫受身","After a hit, tilt the stick to direct Wirefall.");
        ROW(en ? "Item Box" : "道具箱","选择替换技，分别设置红书与蓝书","Choose Switch Skills for each scroll.");
        break;
    }
    while (n<9) notes_row(ui,n++,"","");
#undef ROW
}
#undef NOTE_XA
#undef NOTE_DIR
#undef NOTE_R
#undef NOTE_ZL
#undef NOTE_ZR
#undef NOTE_B
#undef NOTE_A
#undef NOTE_X
#undef NOTE_ICON

static Word notes_draw(Word ui, Word b, Word c, Word d)
{
    if (!notes_rise_page(ui)) return notes_draw_orig(ui,b,c,d);
    /* Let GU paint the weapon name, icon and paging controls. */
    FIELD(uint8_t,ui,82) = 0;
    Word result = notes_draw_orig(ui,b,c,d);
    FIELD(uint8_t,ui,82) = NOTES_RISE;
    Word cursor = FIELD(Word,ui,76);
    Call get_page = (Call)(uintptr_t)FIELD(Word,FIELD(Word,cursor,0),36);
    unsigned page = get_page(cursor,0,0,0);
    bool tips = page==NOTES_PAGES-1;
    Word scene = FIELD(Word,ui,36);
    call(0x54533c,scene,0,!tips,0);
    call(0x54533c,scene,0x10,tips,0);
    call(0x54533c,scene,0x13,0,0);
    if (!tips) notes_commands(ui,page);
    else {
        notes_text(ui,3,2,CB_TEXT("凌光风格　推荐连段","Radiant Ascension  /  Combos"));
        notes_text(ui,0x11,1,CB_TEXT(
            "<COL 008000FF>【先强化盾】</COL>\r\n"
            "剑模式蓄力二连斩，剑能量变黄或红后装瓶。\r\n"
            "变斧使出大解，起手按防御键，消耗瓶强化盾。\r\n"
            "<COL 008000FF>【超解接全解放】</COL>\r\n"
            "盾强化后再装瓶，用剑攻击，攒到黄色以上。\r\n"
            "X+A超解，点按只补空瓶，长按装填或强化。\r\n"
            "趁收招再按一次相同按键，接全解放斩。\r\n"
            "砸地前自动装瓶，剑能量不足时不装瓶。\r\n"
            "<COL 008000FF>【增幅中，红盾防御点成功】</COL>\r\n"
            "点按X+A反击超解，长按约0.2秒直接全解放。",
            "<COL 008000FF>Charge the shield</COL>\r\n"
            "Use charged double slashes. Load at yellow or red.\r\n"
            "Morph to Axe. Press Guard as AED starts.\r\n"
            "<COL 008000FF>SAED into Full Release</COL>\r\n"
            "Load again, then build yellow or red energy.\r\n"
            "X+A: tap loads if empty. Hold to load or upgrade.\r\n"
            "Repeat the input in recovery to reload and slam.\r\n"
            "Below yellow, the slam will not reload.\r\n"
            "<COL 008000FF>Boost + charged shield guard point</COL>\r\n"
            "Tap X+A for SAED. Hold 0.2s for Full Release."));
    }
    return result;
}

static void install_cb_notes(void)
{
    const struct { Word address, first, second; Call replacement; Call *original; } hooks[] = {
        {0x646a3c,0xe92d4010,0xe1a04000,notes_open,&notes_open_orig},
        {0x646ad0,0xe92d4ff0,0xe24dd03c,notes_draw,&notes_draw_orig},
        {0x5b0f70,0xe92d4ff0,0xe24dd02c,notes_list,&notes_list_orig},
        {0x5b1294,0xe5d01058,0xe3510002,notes_count,&notes_count_orig},
    };
    const unsigned total = sizeof(hooks)/sizeof(hooks[0]);
    if (FIELD(uint8_t,base,0x163afe4+NOTES_CB)!=NOTES_PAGES) {
        forge_log(2,"[rise-cb] unexpected CB guide page count");
        return;
    }
    for (unsigned i=0; i<total; ++i) {
        Word address = hooks[i].address;
        Word first = FIELD(Word,base,address), second = FIELD(Word,base,address+4);
        if ((first!=hooks[i].first || second!=hooks[i].second) &&
            (first!=0xe51ff004 || !second)) {
            forge_log(2,"[rise-cb] unsupported guide entry %x",address);
            return;
        }
    }
    for (unsigned i=0; i<total; ++i) {
        forge_hook_create((void *)(uintptr_t)(base+hooks[i].address),
            (void *)hooks[i].replacement,(void **)hooks[i].original);
        if (!*hooks[i].original) {
            forge_log(2,"[rise-cb] guide hook failed at %x",hooks[i].address);
            return;
        }
    }
    notes_ready = true;
}
