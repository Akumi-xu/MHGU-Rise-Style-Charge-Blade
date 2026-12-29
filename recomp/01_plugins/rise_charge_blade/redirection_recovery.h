/* Both weapons choose the most depleted gauge relative to its own recharge. */
static unsigned refund_redirection_bug(float *remaining,const float *duration,unsigned count)
{
    unsigned selected = count;
    float missing = 0.f;
    for (unsigned i = 0; i < count; ++i) {
        if (remaining[i] <= 0.f || duration[i] <= 0.f) continue;
        float ratio = remaining[i] / duration[i];
        if (ratio > missing) {
            missing = ratio;
            selected = i;
        }
    }
    if (selected == count) return count;
    float before = remaining[selected];
    float left = before - duration[selected] * .5f;
    remaining[selected] = left > 0.f ? left : 0.f;
    return selected;
}
