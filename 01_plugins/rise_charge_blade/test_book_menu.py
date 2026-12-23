from pathlib import Path
import subprocess as sp
from unicorn import Uc,UC_ARCH_ARM,UC_MODE_ARM
from unicorn.arm_const import UC_ARM_REG_SP,UC_ARM_REG_LR,UC_ARM_REG_R0,UC_ARM_REG_PC
from tempfile import TemporaryDirectory
cb=Path(__file__).resolve().parent
temporary=TemporaryDirectory(prefix="cb-menu-")
lab=Path(temporary.name)
s=(cb/'style.c').read_text(encoding="utf8")
b=(cb/'books.inc').read_text(encoding="utf8")
skills=(cb/'counter.inc').read_text(encoding="utf8")
src=s[:s.index("static Word call(")]+r'''
static Word call(Word,Word,Word,Word,Word);
unsigned writes, reject;
bool forge_fs_mountSaveData(void) { return !reject; }
void forge_fs_unmountSaveData(void) {}
'''+s[s.index("static Word current_box("):s.index("static uint16_t set_selected(")]+s[s.index("static void set_text("):s.index("static bool shows_rise(")]+skills[skills.index("enum SilkSkill {"):skills.index("static enum SilkSkill active_silk;")]+b[:b.index("static bool book_slide_enabled(")]+r'''
static Word scroll_book_actor;
static bool scroll_blue;
'''+b[b.index("static bool book_slide_enabled("):b.index("static void update_book_arts(")]+r'''
static unsigned hints=1;
static unsigned rise_button_hints(void){return hints;}
static unsigned rise_set_button_hints(unsigned v){if(reject)return 0;hints=v;return 1;}
#include "book_menu.inc"
/* Memory-backed files exercise the real load, migration and save code. */
static uint8_t disk[28];
static unsigned disk_size;
void* fopen(const char *path, const char *mode) {
  if(mode[0]=='r' && (!disk_size || (path!=book_settings_path)!=(disk_size==28)))return 0;
  return disk;
}
Word fread(void *out, Word unit, Word n, void *file) {
  if(unit!=1 || file!=disk)return 0;
  if(n>disk_size)n=disk_size;
  for(unsigned i=0;i<n;i++)((uint8_t*)out)[i]=disk[i];
  return n;
}
Word fwrite(const void *in, Word unit, Word n, void *file) {
  if(unit!=1 || file!=disk || n!=24)return 0;
  for(unsigned i=0;i<n;i++)disk[i]=((const uint8_t*)in)[i];
  disk_size=n;writes++;return n;
}
int fclose(void *a) {return 0;}
enum { BOX = 0x30000, MENU=0x31000, DOWN=0x32000, EQUIP=0x40000, PAD=0x90000, LOCAL=0xa0000, GUI=0xb0000 };
#define STATE FIELD(Word,BOX,128)
#define ROW FIELD(uint8_t,BOX,25)
#define TOTAL FIELD(uint16_t,BOX,32)
#define PRESS FIELD(Word,PAD,PRESSED)
#define KEY(v) do { PRESS=(v); tick_menu(BOX,0,0,0); } while (0)
#define TAG FIELD(uint16_t,set_row(EQUIP,0),SELECTED_TAG)
#define CHARACTER FIELD(Word,GUI+0x200,64)
#define ASSERT(x) do { if (!(x)) return __LINE__; } while (0)
static unsigned check_saves(void) {
  static const uint8_t rcb3[20]={0x52,0x43,0x42,0x33,0,2,1,3,0,4,1,2,0,3,1,4,0x55,1,0,0};
  CHARACTER=0;
  ASSERT(load_skills() && skill_save.options==0 && !writes);
  /* Legacy RCB1 marked slots, then the 16-byte RCB2 without an options word. */
  disk_size=28;disk[0]=0x52;disk[1]=0x43;disk[2]=0x42;disk[3]=0x31;
  disk[4]=184;disk[5]=0x80;disk[6]=188;
  books_loaded=false;
  ASSERT(book_selection(0,0)==1 && book_selection(0,1)==2 && skill_save.options==0);
  for(unsigned i=0;i<20;i++)disk[i]=rcb3[i];
  disk_size=16;disk[3]=0x32;books_loaded=false;
  ASSERT(book_selection(1,0)==1 && book_selection(1,1)==1 && skill_save.options==0);
  disk_size=20;disk[3]=0x33;books_loaded=false;
  for(CHARACTER=0;CHARACTER<BOOK_CHARACTERS;CHARACTER++){
    ASSERT(!book_selection(0,BOOK_RELOAD_SLOT) && !book_selection(1,BOOK_RELOAD_SLOT));
    ASSERT(book_selection(0,BOOK_SPLIT)==(CHARACTER!=1));
    ASSERT(book_selection(0,BOOK_SLOTS)==1 && book_selection(1,BOOK_SLOTS)==0);
    for(unsigned i=0;i<CB_SKILL_COUNT;i++)ASSERT(cb_skill_level(i)==0);
  }
  ASSERT(!writes && !write_book_selection(0,BOOK_SKILL_SLOT,1));
  /* A v0.18 RCB3 with all nine levels set must keep its existing stride. */
  Word bits=0x155;
  for(unsigned c=0;c<3;c++)for(unsigned i=0;i<3;i++)bits|=(1+(c+i)%3)<<(9+c*6+i*2);
  for(unsigned i=0;i<4;i++)disk[16+i]=bits>>(8*i);
  books_loaded=false;
  for(CHARACTER=0;CHARACTER<BOOK_CHARACTERS;CHARACTER++){
    for(unsigned i=0;i<3;i++)ASSERT(cb_skill_level(i)==1+(CHARACTER+i)%3);
    ASSERT(book_active_skills()==3 && !cb_skill_level(CB_DEFENSE_GRINDER) && !cb_skill_level(CB_DISCHARGE_GUARD));
    ASSERT(!write_book_selection(1,BOOK_SKILL_SLOT+CB_DEFENSE_GRINDER,2));
    ASSERT(!write_book_selection(0,BOOK_SKILL_SLOT+CB_DISCHARGE_GUARD,1));
    ASSERT(write_book_selection(0,BOOK_SKILL_SLOT+CB_RAPID_MORPH,0));
    ASSERT(write_book_selection(1,BOOK_SKILL_SLOT+CB_DEFENSE_GRINDER,1+CHARACTER%2));
    ASSERT(!write_book_selection(0,BOOK_SKILL_SLOT+CB_DISCHARGE_GUARD,1));
    ASSERT(write_book_selection(1,BOOK_SKILL_SLOT+CB_POWER_PROLONGER,0));
    ASSERT(write_book_selection(0,BOOK_SKILL_SLOT+CB_DISCHARGE_GUARD,1));
  }
  ASSERT(disk_size==24 && writes==12);
  for(unsigned i=0;i<16;i++)ASSERT(disk[i]==rcb3[i]);
  ASSERT(disk[16]==0x55 && (disk[17]&1)==1);
  ASSERT(disk[20]==0x65 && disk[21]==5 && !disk[22] && !disk[23]);
  books_loaded=false;skill_save.options=skill_save.extra=0;
  for(CHARACTER=0;CHARACTER<BOOK_CHARACTERS;CHARACTER++){
    unsigned levels[]={0,0,1+(CHARACTER+2)%3,1+CHARACTER%2,1};
    for(unsigned i=0;i<CB_SKILL_COUNT;i++){
      unsigned level=levels[i];
      ASSERT(cb_skill_level(i)==level);
      ASSERT(book_selection(0,BOOK_SKILL_SLOT+i)==level && book_selection(1,BOOK_SKILL_SLOT+i)==level);
    }
  }
  CHARACTER=0;
  ASSERT(!cb_skill_level(CB_SKILL_COUNT) && !cb_skill_level((enum CbSkill)-1));
  ASSERT(!write_book_selection(0,BOOK_SKILL_SLOT+CB_SKILL_COUNT,1));
  ASSERT(!write_book_selection(1,BOOK_SKILL_SLOT,4) && !write_book_selection(0,BOOK_SPLIT,2));
  ASSERT(!write_book_selection(1,BOOK_SKILL_SLOT+CB_DEFENSE_GRINDER,3));
  ASSERT(!write_book_selection(0,BOOK_SKILL_SLOT+CB_DISCHARGE_GUARD,2));
  /* A short extension must not retain bits from the previous read. */
  for(disk_size=20;disk_size<24;disk_size++){
    books_loaded=false;skill_save.extra=0xfff;
    ASSERT(cb_skill_level(CB_OFFENSIVE_GUARD)==3 && !skill_save.extra);
  }
  disk[20]=0x6b;books_loaded=false;
  ASSERT(book_active_skills()==1 && cb_skill_level(CB_OFFENSIVE_GUARD)==3);
  CHARACTER=1;ASSERT(cb_skill_level(CB_DEFENSE_GRINDER)==2 && cb_skill_level(CB_DISCHARGE_GUARD)==1);
  for(unsigned i=0;i<4;i++)disk[16+i]=bits>>(8*i);
  books_loaded=false;
  ASSERT(book_active_skills()==3 && skill_save.options==bits && !skill_save.extra);
  CHARACTER=0;ASSERT(writes==12);
  /* A per-scroll route must not consume one of the three shared skills. */
  for(CHARACTER=0;CHARACTER<BOOK_CHARACTERS;CHARACTER++){
    ASSERT(!write_book_selection(0,BOOK_RELOAD_SLOT,2));
    ASSERT(write_book_selection(CHARACTER%2,BOOK_RELOAD_SLOT,1));
  }
  books_loaded=false;
  for(CHARACTER=0;CHARACTER<BOOK_CHARACTERS;CHARACTER++){
    ASSERT(book_selection(CHARACTER%2,BOOK_RELOAD_SLOT)==1);
    ASSERT(!book_selection(1-CHARACTER%2,BOOK_RELOAD_SLOT));
    ASSERT(book_active_skills()==3 && skill_save.options==bits);
    ASSERT(write_book_selection(CHARACTER%2,BOOK_RELOAD_SLOT,0));
  }
  CHARACTER=0;
  return 0;
}
static unsigned fail, arts, markers[0x60], visible[0x60], detail, loaded, mode, sdk_row;
static const char *title, *name, *description, *prompt, *label[0x60], *choice[0x60];
static Word draw_prompt(Word a,Word text,Word c,Word d){prompt=(const char*)text;return 1;}
static Word desc(Word down,Word kind,Word row,Word page) {if(row>=6)fail=__LINE__;return 1;}
static Word call(Word addr, Word a,Word b,Word c,Word d) {
  switch(addr){
    case PLAYER_RECORD: return LOCAL;
    case 0x55d2b4: return a;
    case 0x65cb3c: return GUI+0x900;
    case 0x548f94: STATE=b;return 0;
    case 0x545600: return 1;
    case 0x56e528: if (a==MENU && b==12)arts=c; if (a==DOWN && b==6)detail=c; return 1;
    case 0x56e530: if(a==MENU && c==1)markers[b]=d; if(a==MENU && c==3)visible[b]=d;return 1;
    case 0x56ea08:
      if (!d)fail=__LINE__;
      if(a==MENU && b==5 && c==3)title=(const char*)d;
      if(a==DOWN && b==2 && c==2)name=(const char*)d;
      if(a==DOWN && b==3 && c==2)description=(const char*)d;
      if(a==MENU && b>=7 && b<=0x47 && c==2)label[b]=(const char*)d;
      if(a==MENU && b>=7 && b<=0x47 && c==3)choice[b]=(const char*)d;
      return 1;
    case 0x54edec:TOTAL=b;ROW=0;FIELD(Word,BOX,40)=0;return 1;
    case 0x54ee34:FIELD(Word,BOX,40)=c;return 1;
    case 0x54ee98:if(b&0x10)ROW=ROW?ROW-1:TOTAL-1; if(b&0x40)ROW=ROW+1>=TOTAL?0:ROW+1;return 1;
    case 0x548e24:return describe(DOWN,0,ROW,0);
    default:return 0;
  }
}
static Word open_test(Word a,Word b, Word c, Word d){
  FIELD(Word,BOX,4)=MENU;FIELD(Word,BOX,8)=DOWN;
  STATE=1;ROW=0; TOTAL=loaded; FIELD(Word,BOX,40)=mode;
  arts=1;detail=1;markers[7]=1;
  return 1;
}
static Word tick_test(Word a,Word b, Word c,Word d) {
  if (STATE==1){
    if(PRESS&0x50) {
      call(0x54ee98,BOX+12,PRESS,0,0);
      if(ROW<6 || !sdk_row) call(0x548e24,BOX,0,0,0);
    } else if(PRESS&ACCEPT){
      if (ROW==6 && sdk_row)STATE=2;
      else if(ROW>=6)fail=__LINE__;
      else STATE=ROW==FIELD(Word,MENU,104)?5:2;
    }
  } else if(STATE==2) {
    if(PRESS&0x4000)STATE=1;
    else if(PRESS&ACCEPT)STATE=(ROW==6 && sdk_row)?5:3;
  } else if(STATE==3){
    if(ROW>=6)fail=__LINE__;
    FIELD(Word,MENU,104)=ROW;
    STATE=4;
  } else if(STATE==4)STATE=5;
  return 1;
}
__attribute__((section(".entry"))) unsigned test(void){
  installed=true;base=0x100000;
  native_description=desc;native_open=open_test;native_tick=tick_test;
  FIELD(Word,base,PLAYER_MANAGER)=1;
  FIELD(uint8_t,LOCAL,WEAPON_KIND)=CHARGE_BLADE;
  FIELD(Word,MENU,100)=CHARGE_BLADE;
  FIELD(Word,base,EQUIP_BOX)=EQUIP;
  FIELD(Word,base,MENU_PAD)=PAD;
  FIELD(Word,base,0x1838eb8)=GUI+0x100;
  FIELD(Word,base,0x1838bd8)=GUI+0x100;
  FIELD(Word,GUI+0x900,0)=GUI+0xa00;
  FIELD(Word,GUI+0xa00,0x64)=(Word)draw_prompt;
  FIELD(Word,GUI+0x100,0)=GUI;
  FIELD(Word,base,0x188c76c)=GUI+0x200;
  unsigned error=check_saves();if(error)return error;
  FIELD(Word,MENU,0x24)=GUI+0x300;
  FIELD(Word,GUI+0x300,0xf8)=GUI+0x500;
  FIELD(Word,GUI+0x500,4*7)=GUI+0x600;
  FIELD(Word,GUI+0x600,0xdc)=GUI+0x700;
  FIELD(Word,GUI+0x700,0x9c)=GUI+0x800;
  loaded=1;open_menu(BOX,MENU,DOWN,0);ASSERT(!style_box && TOTAL==1);
  loaded=8;open_menu(BOX,MENU,DOWN,0);ASSERT(!style_box && TOTAL==8);
  loaded=6;FIELD(Word,MENU,100)=7;open_menu(BOX,MENU,DOWN,0);ASSERT(!style_box && TOTAL==6);
  FIELD(Word,MENU,100)=CHARGE_BLADE;
  for(unsigned lang=0;lang<3;lang++)for(unsigned source=0;source<3;source++)for(unsigned col=0;col<2;col++){
    bool english=lang==2;
    FIELD(Word,GUI,0x24)=english?1:lang+7;
    FIELD(uint16_t,GUI+0x800,4)=col?4:3;
    TAG=0;FIELD(Word,MENU,104)=0;
    skill_save=(struct SkillSave){.magic=BOOK_MAGIC};books_loaded=true;
    skill_save.pages[0][0].skill[1]=skill_save.pages[0][1].skill[1]=SILK_COUNTER;
    loaded=source?7:6;mode=source==2?3:0;sdk_row=source==2;
    open_menu(BOX,MENU,DOWN,0);ASSERT(TOTAL==7+sdk_row && ROW==0);
    KEY(0x10);ASSERT(ROW==6+sdk_row && !arts);
    KEY(ACCEPT);ASSERT(STATE==2);KEY(0x4000);ASSERT(STATE==1 && !TAG && !book_view);
    KEY(ACCEPT);KEY(ACCEPT);ASSERT(STATE==3);KEY(0);ASSERT(STATE==4 && ROW==0 && TAG==RISE_TAG);
    KEY(0);ASSERT(STATE==1 && book_view==BOOK_PAGE && edit_book==0 && ROW==0 && !arts && !detail);
    ASSERT(title==book_titles[english][0] && book_rows==(english?book_rows_en:book_rows_zh));
    for(unsigned page=0;page<2;page++) {
      ASSERT(page==edit_book);
      KEY(SETTINGS);
      ASSERT(book_view==BOOK_SETUP && TOTAL==5 && ROW==0 && title==book_rows[BOOK_SETTINGS].name);
      ASSERT(label[10]==book_skill_titles[english][page?3:0]);
      ASSERT(name==book_rows[BOOK_BUTTONS].choices[page]);
      if(col)ASSERT(visible[7] && visible[8] && visible[9] && !visible[10] && visible[0x46] && !visible[0x47]);
      KEY(0x4000);ASSERT(book_view==BOOK_PAGE && ROW==BOOK_SETTINGS && edit_book==page);
      KEY(0x40);
      for(unsigned row=0;row<BOOK_SETTINGS;row++){
        ASSERT(ROW==row);
        ASSERT(name==book_rows[row].choices[current_book_choice(row)]);
        if(col)ASSERT(visible[book_nodes[row]] && choice[book_nodes[row]]);
        unsigned old=current_book_choice(row), n=writes, oldtag=TAG;
        KEY(ACCEPT);ASSERT(book_view==BOOK_PICKER && ROW==old && markers[book_nodes[old]]);
        if(col)ASSERT(!visible[book_nodes[row]]);
        KEY(0x40);KEY(0x6000);ASSERT(book_view==BOOK_PAGE && ROW==row && current_book_choice(row)==old && n==writes && oldtag==TAG);
        for(unsigned v=0;v<book_rows[row].count;v++){
          KEY(ACCEPT);ASSERT(book_view==BOOK_PICKER);ROW=v;KEY(ACCEPT);
          ASSERT(book_view==BOOK_PAGE && ROW==row && current_book_choice(row)==v);
          ASSERT(name==book_rows[row].choices[v]);
          if(col)ASSERT(choice[book_nodes[row]]==(english?book_summary_en[row][v]:book_rows[row].choices[v]));
        }
        KEY(0x40);
      }
      ASSERT(ROW==BOOK_SETTINGS && name==book_rows[BOOK_SETTINGS].name);
      if(col)ASSERT(!visible[book_nodes[BOOK_SETTINGS]]);
      KEY(ACCEPT);ASSERT(book_view==BOOK_SETUP && TOTAL==5 && ROW==0);
      unsigned oldtag=TAG;
      for(unsigned slot=0;slot<2;slot++){
        unsigned option=slot?BOOK_SLIDE:BOOK_BUTTONS;
        unsigned old=slot?0:page,n=writes;
        ASSERT(ROW==slot && current_book_choice(option)==old && name==book_rows[option].choices[old]);
        if(col)ASSERT(visible[book_nodes[slot]] && choice[book_nodes[slot]]==
          (english?book_summary_en[option][old]:book_rows[option].choices[old]));
        KEY(ACCEPT);ASSERT(book_view==BOOK_PICKER && pick_row==option && ROW==old && markers[book_nodes[old]]);
        if(col)ASSERT(!visible[7] && !visible[8]);
        KEY(0x40);KEY(0x6000);ASSERT(book_view==BOOK_SETUP && ROW==slot && current_book_choice(option)==old && n==writes);
        KEY(ACCEPT);KEY(0x40);reject=1;KEY(ACCEPT);reject=0;
        ASSERT(book_view==BOOK_PICKER && current_book_choice(option)==old && n==writes);
        KEY(ACCEPT);ASSERT(book_view==BOOK_SETUP && ROW==slot && current_book_choice(option)==!old && n+1==writes);
        ASSERT(name==book_rows[option].choices[!old] && edit_book==page && oldtag==TAG);
        ASSERT(book_selection(0,BOOK_SPLIT)==!page && book_selection(1,BOOK_SPLIT)==!page);
        ASSERT(book_selection(1-page,BOOK_SLOTS)==page && book_selection(page,BOOK_SLOTS)==slot);
        scroll_book_actor=LOCAL;
        scroll_blue=page;
        book_session.actor=0;
        ASSERT(book_slide_enabled(LOCAL)==!slot);
        book_session.actor=LOCAL;
        book_session.character=CHARACTER;
        ASSERT(book_slide_enabled(LOCAL)==!slot);
        unsigned active_character=CHARACTER;
        CHARACTER=BOOK_CHARACTERS;
        ASSERT(!book_slide_enabled(LOCAL));
        CHARACTER=active_character;
        book_session.character=(CHARACTER+1)%BOOK_CHARACTERS;
        ASSERT(book_slide_enabled(LOCAL)==!slot);
        book_session.character=CHARACTER;
        scroll_blue=!page;
        ASSERT(book_slide_enabled(LOCAL)==!page);
        KEY(0x40);
      }
      ASSERT(ROW==2 && name==book_rows[BOOK_HINTS].choices[hints]);
      unsigned before=hints, book_writes=writes;
      KEY(ACCEPT);ASSERT(title==book_rows[BOOK_HINTS].name && ROW==before);
      KEY(0x40);KEY(0x4000);ASSERT(ROW==2 && hints==before);
      KEY(ACCEPT);KEY(0x40);reject=1;KEY(ACCEPT);reject=0;
      ASSERT(book_view==BOOK_PICKER && hints==before);
      KEY(ACCEPT);ASSERT(book_view==BOOK_SETUP && ROW==2 && hints==!before);
      ASSERT(writes==book_writes && TAG==oldtag);
      KEY(0x40);ASSERT(ROW==3 && name==book_rows[BOOK_SKILLS].name);
      KEY(ACCEPT);ASSERT(book_view==BOOK_SKILL_LIST && TOTAL==5 && ROW==0);
      ASSERT(title==book_skill_titles[english][page?3:0]);
      if(col)ASSERT(visible[7] && visible[8] && visible[9] && visible[10] && visible[0x46] && !visible[0x47]);
      /* Red: fill with the original three, preview both locked skills, then
         replace the first two. Blue: verify all five choices and clear them. */
      for(unsigned pass=0;pass<(page?1:2);pass++)for(unsigned i=0;i<CB_SKILL_COUNT;i++){
        unsigned option=BOOK_SKILL_FIRST+i, max=book_skill_max[i], n=writes;
        unsigned old=(page?i>=2:pass && i<3)?max:0;
        ASSERT(ROW==i && current_book_choice(option)==old && name==book_rows[option].choices[old]);
        ASSERT(label[book_nodes[i]]==book_rows[option].name);
        KEY(ACCEPT);ASSERT(book_view==BOOK_PICKER && TOTAL==max+1 && ROW==old && markers[book_nodes[old]]);
        ASSERT(title==book_rows[option].name);
        KEY(0x40);KEY(0x6000);ASSERT(book_view==BOOK_SKILL_LIST && ROW==i && cb_skill_level(i)==old && n==writes);
        if((page && i<2) || (!page && !pass && i>=3)){
          KEY(ACCEPT);ASSERT(prompt==book_full_hint[english]);
          for(unsigned level=1;level<=max;level++){
            KEY(0x40);ASSERT(name==book_rows[option].choices[level]);
            ASSERT(description==(max==1?book_rows[option].description:cb_level_details[english][i][level-1]));
            KEY(ACCEPT);ASSERT(book_view==BOOK_PICKER && description==book_full_hint[english]);
            ASSERT(book_active_skills()==3 && !cb_skill_level(i) && writes==n);
          }
          KEY(0x4000);ASSERT(book_view==BOOK_SKILL_LIST && ROW==i);
          KEY(0x40);continue;
        }
        if(pass && i==CB_OFFENSIVE_GUARD){KEY(0x40);continue;}
        if(pass && i==CB_RAPID_MORPH){
          /* A full list still allows editing a selected skill. */
          KEY(ACCEPT);KEY(0x10);KEY(ACCEPT);
          ASSERT(book_view==BOOK_SKILL_LIST && cb_skill_level(i)==2 && book_active_skills()==3);
          KEY(ACCEPT);KEY(0x40);KEY(ACCEPT);n+=2;
          ASSERT(cb_skill_level(i)==3 && writes==n);
        }
        unsigned clearing=old!=0;
        for(unsigned k=0;k<(clearing?1:max);k++){
          unsigned level=clearing?0:k+1;
          KEY(ACCEPT);KEY(0x40);ASSERT(ROW==level && name==book_rows[option].choices[level]);
          ASSERT(description==(!level || max==1?book_rows[option].description:cb_level_details[english][i][level-1]));
          reject=1;KEY(ACCEPT);reject=0;
          ASSERT(book_view==BOOK_PICKER && cb_skill_level(i)==old && writes==n && description!=book_full_hint[english]);
          KEY(ACCEPT);ASSERT(book_view==BOOK_SKILL_LIST && ROW==i && name==book_rows[option].choices[level]);
          ASSERT(cb_skill_level(i)==level && book_selection(1-page,BOOK_SKILL_SLOT+i)==level && writes==n+1);
          ASSERT(title==book_skill_titles[english][book_active_skills()]);
          if(col)ASSERT(visible[book_nodes[i]] && choice[book_nodes[i]]==
            (english?book_summary_en[option][level]:book_rows[option].choices[level]));
          ASSERT(TAG==oldtag && book_selection(page,BOOK_SPLIT)==!page && book_selection(page,BOOK_SLOTS)==1);
          old=level;n++;
        }
        KEY(0x40);
      }
      KEY(0x4000);ASSERT(book_view==BOOK_SETUP && ROW==3 && TOTAL==5 && label[10]==book_skill_titles[english][page?0:3]);
      if(col)ASSERT(visible[9] && !visible[10] && visible[0x46]);
      KEY(0x40);ASSERT(ROW==4 && name==book_rows[BOOK_RELOAD].choices[0]);
      KEY(ACCEPT);ASSERT(book_view==BOOK_PICKER && ROW==0 && TOTAL==2);
      KEY(0x40);KEY(ACCEPT);ASSERT(book_view==BOOK_SETUP && ROW==4);
      books_loaded=false;
      scroll_blue=page;
      ASSERT(book_reload_thrust(LOCAL) && book_selection(1-page,BOOK_RELOAD_SLOT)==page);
      ASSERT(book_active_skills()==(page?0:3) && book_selection(page,BOOK_SLOTS)==1);
      KEY(0x4000);ASSERT(book_view==BOOK_PAGE && ROW==BOOK_SETTINGS && TOTAL==6);
      KEY(0x40);
      KEY(0x200);ASSERT(ROW==0 && title==book_titles[english][edit_book]);
    }
    KEY(0x4000);ASSERT(!book_view && ROW==rise_row && TOTAL==rise_row+1 && detail && !arts);
    ASSERT(markers[rise_style_node()] && !markers[7]);
    KEY(SETTINGS);ASSERT(book_view==BOOK_PAGE);KEY(0x4000);
    KEY(0x40);ASSERT(ROW==0 && arts==!sdk_row);
    if(sdk_row) {KEY(0x10);KEY(0x10);ASSERT(ROW==6);KEY(ACCEPT);KEY(ACCEPT);}
    else { KEY(ACCEPT);KEY(ACCEPT);KEY(0);KEY(0); }
    ASSERT(STATE==5 && !TAG && !book_view && arts);
    if(fail)return fail;
  }
  return 0;
}
'''
(lab/'menu.c').write_text(src,encoding='utf8')
(lab/'menu.ld').write_text("SECTIONS { . = 0x10000; .text : { *(.entry) *(.text*) *(.rodata*) } .data : { *(.data*) } .bss : { *(.bss*) } }")
sp.run(['arm-none-eabi-gcc','-marm','-mcpu=cortex-a57','-O2','-ffreestanding','-fno-builtin','-nostdlib','-I',str(cb),'-T',str(lab/'menu.ld'),str(lab/'menu.c'),'-o',str(lab/'menu.elf')],check=True)
sp.run(['arm-none-eabi-objcopy','-O','binary',str(lab/'menu.elf'),str(lab/'menu.bin')],check=True)
u=Uc(UC_ARCH_ARM,UC_MODE_ARM);u.mem_map(0x10000,0x2000000);u.mem_write(0x10000,(lab/'menu.bin').read_bytes())
u.reg_write(UC_ARM_REG_SP,0x2fe00);u.reg_write(UC_ARM_REG_LR,0x2fff0);u.emu_start(0x10000,0x2fff0,count=10000000)
rc=u.reg_read(UC_ARM_REG_R0); pc=u.reg_read(UC_ARM_REG_PC)
assert pc==0x2fff0 and rc==0,(hex(pc),rc,src.splitlines()[rc-1] if rc and rc<len(src.splitlines()) else '')
print("PASS ARM menu: RCB1/2/3, 20/24-byte save and short extension, 3 hunters, 5 shared skills (max 3), full-list preview/edit/reject, 3 locales x 3 style lists x 2 layouts, first select/cancel, 2 scrolls, X and row 6 setup, shared controls, per-scroll slide and reload, picker/cancel/failure, native Arts, SDK Arts and passthrough")

temporary.cleanup()
