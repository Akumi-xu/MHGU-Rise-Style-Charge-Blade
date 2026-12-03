static Word radial_native_object(Word offset)
{
    Word reference = FIELD(Word, base, offset);
    return reference ? FIELD(Word, reference, 0) : 0;
}

enum { RADIAL_POUCH_SLOTS = 50, RADIAL_POUCH_FIRST = 0x1a, RADIAL_ITEM_CURSOR = 0x3298 };
struct RadialPouchSlot { uint16_t item, count; };
_Static_assert(sizeof(struct RadialPouchSlot) == 4, "GU pouch slot layout");

static bool radial_craft_room(const struct RadialRecipe *recipe)
{
    Word pouch = radial_native_object(RADIAL_POUCH_REF);
    Word context = radial_native_object(RADIAL_CONTEXT_REF);
    if (!pouch || !context) return false;
    unsigned mode = FIELD(Word, context, 0x1c);
    unsigned group = mode == 5 || mode == 6 || mode == 8 ? 2 : (mode >= 2 && mode <= 4);
    unsigned end = FIELD(Word, base, RADIAL_POUCH_LIMITS + 4 * group);
    if (end > RADIAL_POUCH_SLOTS) return false;
    /* Normal items can enter the field pouch. Slots 24–31 are reserved. */
    for (unsigned slot = 0; slot < end; ++slot) {
        if (slot >= 24 && slot < 32) continue;
        struct RadialPouchSlot entry = FIELD(struct RadialPouchSlot, pouch,
            RADIAL_POUCH_FIRST + sizeof(entry) * slot);
        if (!entry.item || ((entry.item == recipe->materials[0] || entry.item == recipe->materials[1]) &&
                            entry.count == 1)) return true;
    }
    return false;
}

static const char *radial_craft_problem(Word actor, const struct RadialRecipe *recipe, unsigned stock)
{
    if (!radial_crafting_ready || !recipe) return "当前无法调合";
    Word manager = radial_native_object(RADIAL_ITEM_MANAGER_REF);
    Word definition = manager ? call(RADIAL_ITEM_DATA, manager, recipe->product, 0, 0) : 0;
    int maximum = definition ? FIELD(int8_t, definition, 0xe) : 0;
    if (maximum <= 0 || FIELD(uint8_t, definition, 0xc) != 0) return "当前无法调合";
    if (stock + recipe->yield > (unsigned)maximum) return "成品已满";
    if (!radial_quantity(actor, recipe->materials[0]) ||
        (recipe->materials[1] && !radial_quantity(actor, recipe->materials[1])))
        return "调合材料不足";
    if (!stock && !radial_craft_room(recipe)) return "背包已满";
    return 0;
}

static bool change_radial_stock(Word actor, unsigned item, unsigned from, unsigned to)
{
    if (from != to) call(RADIAL_POUCH_CHANGE, actor, item, (Word)((int)to - (int)from), 0);
    return radial_quantity(actor, item) == to;
}

struct RadialCraftStock {
    Word pouch;
    unsigned product, first, second;
    uint16_t cursor;
    struct RadialPouchSlot slots[RADIAL_POUCH_SLOTS];
};

static bool radial_recipe_contains(const struct RadialRecipe *recipe, unsigned item)
{
    return item && (item == recipe->product || item == recipe->materials[0] || item == recipe->materials[1]);
}

static bool restore_radial_batch(Word actor, const struct RadialRecipe *recipe,
                                 const struct RadialCraftStock *before)
{
    unsigned p = recipe->product, a = recipe->materials[0], b = recipe->materials[1];
    if (radial_native_object(RADIAL_POUCH_REF) != before->pouch) return false;
    change_radial_stock(actor, p, radial_quantity(actor, p), before->product);
    if (b) change_radial_stock(actor, b, radial_quantity(actor, b), before->second);
    change_radial_stock(actor, a, radial_quantity(actor, a), before->first);

    /* GU returns a depleted stack to the first free slot. Put only this
       recipe's stacks back in their original slots, including the field pouch. */
    struct RadialPouchSlot *slots = &FIELD(struct RadialPouchSlot, before->pouch, RADIAL_POUCH_FIRST);
    uint8_t moved[RADIAL_POUCH_SLOTS];
    unsigned moved_count = 0;
    for (unsigned i = 0; i < RADIAL_POUCH_SLOTS; ++i) {
        struct RadialPouchSlot old = before->slots[i];
        if (slots[i].item == old.item && slots[i].count == old.count) continue;
        bool belonged = radial_recipe_contains(recipe, old.item);
        bool belongs = radial_recipe_contains(recipe, slots[i].item);
        if (!belonged && !belongs) continue;
        if ((old.item && !belonged) || (slots[i].item && !belongs)) {
            forge_log(2, "[rise-cb] radial craft rollback: unrelated item in slot %u", i);
            return false;
        }
        moved[moved_count++] = (uint8_t)i;
    }
    for (unsigned i = 0; i < moved_count; ++i) slots[moved[i]] = before->slots[moved[i]];
    FIELD(uint16_t, actor, RADIAL_ITEM_CURSOR) = before->cursor;
    if (radial_quantity(actor, p) == before->product &&
        radial_quantity(actor, a) == before->first && (!b || radial_quantity(actor, b) == before->second))
        return true;
    forge_log(2, "[rise-cb] radial craft rollback could not restore original slots for %u", p);
    return false;
}

static const char *craft_radial_batch(Word actor, const struct RadialRecipe *recipe,
                                      struct RadialCraftStock *receipt)
{
    unsigned stock = recipe ? radial_quantity(actor, recipe->product) : 0;
    const char *problem = radial_craft_problem(actor, recipe, stock);
    if (problem) return problem;

    unsigned first = recipe->materials[0], second = recipe->materials[1];
    unsigned first_stock = radial_quantity(actor, first), second_stock = radial_quantity(actor, second);
    struct RadialCraftStock local;
    if (!receipt) receipt = &local;
    receipt->pouch = radial_native_object(RADIAL_POUCH_REF);
    if (!receipt->pouch) return "当前无法调合";
    receipt->product = stock;
    receipt->first = first_stock;
    receipt->second = second_stock;
    receipt->cursor = FIELD(uint16_t, actor, RADIAL_ITEM_CURSOR);
    for (unsigned i = 0; i < RADIAL_POUCH_SLOTS; ++i)
        receipt->slots[i] = FIELD(struct RadialPouchSlot, receipt->pouch,
            RADIAL_POUCH_FIRST + sizeof(receipt->slots[i]) * i);
    bool consumed = change_radial_stock(actor, first, first_stock, first_stock - 1) &&
        (!second || change_radial_stock(actor, second, second_stock, second_stock - 1));
    /* The last material in a stack can free the slot needed by the product. */
    if (consumed && change_radial_stock(actor, recipe->product, stock, stock + recipe->yield)) return 0;
    if (!restore_radial_batch(actor, recipe, receipt)) return "调合结算失败";
    return consumed ? "背包已满" : "当前无法调合";
}

static void craft_radial(Word actor, const struct RadialRecipe *recipe, bool all)
{
    unsigned made = 0;
    const char *problem;
    do {
        problem = craft_radial_batch(actor, recipe, 0);
        if (!problem) made += recipe->yield;
    } while (!problem && all);
    if (made) {
        radial_feedback("调合完成");
        forge_log(1, "[rise-cb] radial crafted %u x%u (Sunbreak recipe %u)", recipe->product, made, recipe->source);
    } else radial_feedback(problem);
}
