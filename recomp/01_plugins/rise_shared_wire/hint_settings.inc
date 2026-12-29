static unsigned hint_character(void)
{
    if (!base) base = forge_mem_getMainTextAddr();
    return base ? book_character() : BOOK_CHARACTERS;
}

static unsigned rise_button_hints(void)
{
    const unsigned character = hint_character();
    if (character < BOOK_CHARACTERS) load_radial_settings();
    return (scroll_hud_options(character).visible & SCROLL_HUD_SKILLS) != 0;
}

static void set_hint_flag(struct ScrollHudOptions *options, bool visible)
{
    options->visible = (options->visible & ~SCROLL_HUD_SKILLS) | (visible ? SCROLL_HUD_SKILLS : 0);
}

static unsigned rise_set_button_hints(unsigned visible)
{
    const unsigned character = hint_character();
    if (character >= BOOK_CHARACTERS || !load_radial_settings()) return 0;
    struct RadialProfile profile = radial_save.profiles[character];
    const bool show = visible != 0;
    if (show == ((profile.hud.visible & SCROLL_HUD_SKILLS) != 0)) return 1;
    set_hint_flag(&profile.hud, show);
    if (!save_radial_profile(character, &profile)) return 0;
    if (radial_editor.character == character) {
        set_hint_flag(&radial_editor.draft.hud, show);
        if (radial_editor.save_requested) set_hint_flag(&radial_editor.request.hud, show);
    }
    forge_log(1, "[rise/hud] character %u button hints %u", character, (unsigned)show);
    return 1;
}
#ifdef RISE_LS_ITEMS
/* The LS adapter calls these entry points from its separate menu translation unit. */
unsigned rise_ls_button_hints(void) { return rise_button_hints(); }
unsigned rise_ls_set_button_hints(unsigned visible) { return rise_set_button_hints(visible); }
#endif
