/* Sunbreak Switch itemmixrecipedata.user.2 recipe numbers, with GU item IDs.
 * Each listed recipe consumes one of each material. Zero marks an absent input. */
struct RadialRecipe { uint16_t product, materials[2]; uint8_t yield, source; };
static const struct RadialRecipe radial_recipes[] = {
    {9, {272, 0}, 1, 0},
    {10, {9, 271}, 1, 1},
    {1717, {1716, 271}, 1, 2},
    {13, {273, 0}, 1, 3},
    {27, {13, 292}, 1, 4},
    {34, {385, 271}, 1, 5},
    {14, {385, 298}, 1, 6},
    {25, {274, 367}, 1, 7},
    {28, {34, 298}, 1, 8},
    {29, {14, 526}, 1, 9},
    {31, {384, 292}, 1, 10},
    {30, {293, 271}, 1, 13},
    {15, {34, 471}, 1, 14},
    {17, {34, 303}, 1, 15},
    {18, {472, 17}, 1, 16},
    {20, {34, 304}, 1, 18},
    {21, {472, 20}, 1, 19},
    {71, {386, 0}, 1, 24},
    {72, {450, 0}, 1, 25},
    {78, {79, 0}, 1, 26},
    {35, {274, 293}, 1, 27},
    {88, {274, 86}, 1, 28},
    {89, {35, 87}, 1, 29},
    {90, {368, 89}, 1, 30},
    {46, {45, 295}, 1, 31},
    {47, {45, 294}, 1, 32},
    {48, {45, 276}, 1, 33},
    {82, {275, 81}, 1, 34},
    {83, {80, 82}, 1, 35},
    {84, {80, 387}, 1, 36},
    {73, {276, 294}, 1, 37},
};

static const struct RadialRecipe *radial_recipe(unsigned product)
{
    for (unsigned i = 0; i < sizeof(radial_recipes) / sizeof(*radial_recipes); ++i)
        if (radial_recipes[i].product == product) return &radial_recipes[i];
    return 0;
}
