#include "harness.h"

/* mcc_hud_anchor_point (port/linux/game/mcc_hud_draw.c) on a 640x480
 * screen's single view: the Xbox's window 48 and 36 in from the viewport,
 * and a safe zone 20 and 10 in. Off, the MCC frame is as before; on, the
 * corners and edge centers are in the safe zone's frame. */
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define MCC_HUD_NATIVE_FRAME 0x4D53
typedef struct { short x0, y0, x1, y1; } rectangle2d;
typedef struct { short x, y; } point2d;
struct bitmap_data { point2d registration_point; short width, height; };
struct hud_placement_definition { point2d offset; short pad; };

static int mcc = 1, safe_zone_on, safe_zone_asked;
static short mcc_weapon_frame = NONE;
#define mcc_cache_tags_loaded() mcc
static long halo_screen_width(void) { return 640; }
static int config_boolean(char const *name)
{
    CHECK(!strcmp(name, "display.mcc_hud_safe_zone"), "asked for %s", name);
    return safe_zone_on;
}
static void hud_safe_zone_bounds(rectangle2d *bounds)
{
    rectangle2d safe = {10, 20, 630, 460};

    safe_zone_asked++;
    *bounds = safe;
}
#include "under_test.inc"

static rectangle2d const viewport = {0, 0, 640, 480};
static rectangle2d const window = {48, 36, 592, 444};

static point2d at(short anchor, short offset_x, short offset_y)
{
    struct hud_placement_definition placement = {{offset_x, offset_y}, 0};
    point2d point = {-1, -1};

    CHECK(mcc_hud_anchor_point(anchor, &placement, NULL, 1.0f, &window, &viewport, &point), "anchor %d", anchor);
    return point;
}

int main(int argc, char **argv)
{
    char const *case_name = argc > 1 ? argv[1] : "";
    /* (the frame each anchor is on, before its offset: 0..3 corners, then
     * top, bottom, left and right edge centers) */
    static short const corners_x[] = {0, 1, 0, 1};
    static short const corners_y[] = {0, 0, 1, 1};
    short anchor;

    CASE("off")
    {
        /* (MCC's frame: the window's gaps less a third, 32 and 24 out) */
        short const x0 = 48 - 32, x1 = 592 + 32, y0 = 36 - 24, y1 = 444 + 24;

        for (anchor = 0; anchor < 4; anchor++)
        {
            point2d point = at(anchor, 5, 7);

            CHECK(point.x == (corners_x[anchor] ? x1 - 5 : x0 + 5), "corner %d x %d", anchor, point.x);
            CHECK(point.y == (corners_y[anchor] ? y1 - 7 : y0 + 7), "corner %d y %d", anchor, point.y);
        }
        CHECK(at(5, 5, 7).x == 320 + 5 && at(5, 5, 7).y == y0 + 7, "top center");
        CHECK(at(6, 5, 7).x == 320 + 5 && at(6, 5, 7).y == y1 - 7, "bottom center");
        CHECK(at(7, 5, 7).x == x0 + 5 && at(7, 5, 7).y == 240 + 7, "left center");
        CHECK(at(8, 5, 7).x == x1 - 5 && at(8, 5, 7).y == 240 + 7, "right center");
        CHECK(!safe_zone_asked, "the safe zone was asked with the setting off");
        return 0;
    }
    CASE("on")
    {
        safe_zone_on = 1;
        for (anchor = 0; anchor < 4; anchor++)
        {
            point2d point = at(anchor, 5, 7);

            CHECK(point.x == (corners_x[anchor] ? 630 - 5 : 10 + 5), "corner %d x %d", anchor, point.x);
            CHECK(point.y == (corners_y[anchor] ? 460 - 7 : 20 + 7), "corner %d y %d", anchor, point.y);
        }
        CHECK(at(5, 5, 7).x == 320 + 5 && at(5, 5, 7).y == 20 + 7, "top center");
        CHECK(at(6, 5, 7).x == 320 + 5 && at(6, 5, 7).y == 460 - 7, "bottom center");
        CHECK(at(7, 5, 7).x == 10 + 5 && at(7, 5, 7).y == 240 + 7, "left center");
        CHECK(at(8, 5, 7).x == 630 - 5 && at(8, 5, 7).y == 240 + 7, "right center");
        CHECK(safe_zone_asked == 12, "the safe zone asked %d times", safe_zone_asked);
        return 0;
    }
    CASE("native")
    {
        struct hud_placement_definition placement = {{0, 0}, MCC_HUD_NATIVE_FRAME};
        point2d point;

        /* (a stock corner layout and the center anchor take the native
         * path, which follows the safe zone itself: hud_calculate_point) */
        safe_zone_on = 1;
        CHECK(!mcc_hud_anchor_point(0, &placement, NULL, 1.0f, &window, &viewport, &point), "native corner");
        placement.pad = 0;
        CHECK(!mcc_hud_anchor_point(4, &placement, NULL, 1.0f, &window, &viewport, &point), "center");
        mcc = 0;
        CHECK(!mcc_hud_anchor_point(5, &placement, NULL, 1.0f, &window, &viewport, &point), "not an MCC map");
        return 0;
    }
    return 2;
}
