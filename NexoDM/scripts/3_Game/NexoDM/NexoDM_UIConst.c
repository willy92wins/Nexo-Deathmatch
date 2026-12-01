class NexoDM_UIConst
{
    static const int COL_ACCENT = ARGB(255, 230, 168, 75);
    static const int COL_GOLD = ARGB(255, 240, 196, 92);
    static const int COL_TEXT = ARGB(255, 226, 224, 214);
    static const int COL_MUTED = ARGB(255, 168, 166, 156);
    static const int COL_DIM = ARGB(255, 120, 118, 110);
    static const int COL_PANEL = ARGB(235, 36, 38, 30);
    static const int COL_LINE = ARGB(110, 150, 130, 80);
    static const int COL_DANGER = ARGB(255, 196, 84, 66);
    static const int COL_TRACK = ARGB(40, 255, 255, 255);
    // The UI blends in linear light: a black panel of alpha a keeps (1 - a) of the LINEAR
    // background, so the Neon mock's sRGB alphas (0.90 / 0.72 / 0.32) read far lighter in game.
    // These are the alphas that keep the mock's sRGB result over a 0.3-0.9 background.
    static const int COL_END_SELECTED = ARGB(250, 0, 0, 0);
    static const int COL_END_HOVER = ARGB(235, 0, 0, 0);
    static const int COL_END_TAB_IDLE = ARGB(143, 0, 0, 0);
    static const int COL_END_TEXT_DIM = ARGB(145, 255, 255, 255);

    static const float COUNTDOWN_SECONDS = 10.0;
}
