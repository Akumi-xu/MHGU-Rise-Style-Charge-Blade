/* GU 1:140 (f_4ce768, variant 8) aligns the hunter to its probed lip and
 * uses common MOT73 -> MOT71 to decide when to stand or resume running.
 * Keep both native clips, root tracks, clocks and collision callbacks live.
 * The existing skeleton callbacks sample only the Sunbreak body pose. */
static bool wall_crest_active(Word actor)
{
    return actor && actor == wall_runner.actor && is_action(actor, 1, 140) &&
        FIELD(uint8_t, actor, ROLL_AREA) == wall_runner.area && combat_active(actor);
}

static float wall_crest_frame(Word actor, unsigned motion)
{
    /* Stock co_0/73 supplies F0–28 before native MOT71 continues. */
    return FIELD(float, actor, FIELD_DRAW_FRAME) + (motion == 71 ? 29.f : 0.f);
}

static Word evaluate_wall_crest_pose(Call native, Word actor, Word b, Word c, Word d)
{
    unsigned motion = FIELD(uint16_t, actor, MAIN_MOTION);
    if ((motion != 73 && motion != 71) || !sample_field_track)
        return native(actor, b, c, d);
    unsigned joints = FIELD(Word, actor, FIELD_SKELETON_JOINTS);
    Word cache = FIELD(Word, actor, FIELD_SKELETON_CACHE);
    Word donor = field_start_track_table(field_actor_bank(actor), 428, 72);
    Word common = FIELD(Word, actor, 0xf04);
    Word bank = common ? FIELD(Word, common, 0x64) : 0;
    if (!cache || !donor || !bank || FIELD(uint16_t, bank, 6) <= motion || joints != FIELD_SLOPE_TRACKS - 2)
        return native(actor, b, c, d);
    Word clip = FIELD(Word, bank, 8 + 4 * motion);
    if (!clip || FIELD(Word, clip, 4) != FIELD_SLOPE_TRACKS) return native(actor, b, c, d);
    Word table = FIELD(Word, clip, 0);
    if (!table) return native(actor, b, c, d);
    /* Stock co_0/73 ends at F28. If GU allows an early walk out of 71
     * the pose ends with the action, including when interrupted. */
    float frame = wall_crest_frame(actor, motion);
    if (!(frame >= 0.f)) return native(actor, b, c, d);
    if (frame > 72.f) frame = 72.f;
    struct FieldSlopeRow pose[FIELD_SLOPE_TRACKS];
    Word cursors[FIELD_SLOPE_TRACKS], original[FIELD_SLOPE_TRACKS];
    unsigned used = 0;
    for (unsigned joint = 0; joint < joints; ++joint) {
        for (unsigned usage = 0; usage < 2; ++usage) {
            Word cursor = cache + joint * FIELD_JOINT_CACHE_SIZE + usage * 0x10;
            Word row = FIELD(Word, cursor, 0);
            if (row < table || row >= table + FIELD_SLOPE_TRACKS * FIELD_SLOPE_TRACK_SIZE ||
                (row - table) % FIELD_SLOPE_TRACK_SIZE) continue;
            /* GU's common bank stores the same joints in a different order. */
            for (unsigned i = 1; i < FIELD_SLOPE_TRACKS; ++i) {
                Word source = donor + i * FIELD_SLOPE_TRACK_SIZE;
                if ((FIELD(Word, source, 0) >> 8) != (FIELD(Word, row, 0) >> 8)) continue;
                if (used == FIELD_SLOPE_TRACKS) break;
                cursors[used] = cursor;
                original[used] = row;
                pose[used].type = usage ? 1 : 2;
                pose[used].value = field_sample_track(source, frame);
                FIELD(Word, cursor, 0) = (Word)(uintptr_t)&pose[used++];
                break;
            }
        }
    }
    Word result = native(actor, b, c, d);
    for (unsigned i = 0; i < used; ++i) FIELD(Word, cursors[i], 0) = original[i];
    return result;
}
