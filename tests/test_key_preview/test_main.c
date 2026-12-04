// T-050 acceptance tests: the settings page shows each key as the deck draws it. deck_core parses the preview
// request (web_preview_parse) and draws the key exactly like the deck, but not rotated (web_preview_render).
#include <string.h>
#include <unity.h>
#include "deck_config.h"
#include "ha_api.h"
#include "key_assets.h"
#include "key_face.h"
#include "key_image.h"
#include "key_view.h"
#include "web_api.h"

static key_def_t def;
static int theme;
static key_image_t a, b;

void setUp(void) { memset(&def, 0xA5, sizeof def); theme = 99; }
void tearDown(void) {}

static void test_parse(void) {
    TEST_ASSERT_EQUAL_INT(0, web_preview_parse("kind=light&entity_id=light.porch&label=Porch%20Light&theme=north-woods",
                                               &def, &theme));
    TEST_ASSERT_EQUAL_INT(KEY_LIGHT, def.kind);
    TEST_ASSERT_EQUAL_STRING("light.porch", def.entity_id);
    TEST_ASSERT_EQUAL_STRING("Porch Light", def.label);
    TEST_ASSERT_EQUAL_INT(KEY_THEME_NORTH_WOODS, theme);
    TEST_ASSERT_EQUAL_INT(0, web_preview_parse("theme=riso-paper&label=Caf%C3%A9+%C2%B0&entity_id=sensor.t&kind=sensor",
                                               &def, &theme));                 /* any order, '+' is a space, UTF-8 */
    TEST_ASSERT_EQUAL_STRING("Caf\xC3\xA9 \xC2\xB0", def.label);
    TEST_ASSERT_EQUAL_INT(KEY_THEME_RISO_PAPER, theme);
    TEST_ASSERT_EQUAL_INT(0, web_preview_parse("kind=weather&entity_id=weather.home&theme=auto", &def, &theme));
    TEST_ASSERT_EQUAL_INT(-1, theme);                                          /* auto: the server follows the sun */
    TEST_ASSERT_EQUAL_STRING("", def.label);
    TEST_ASSERT_EQUAL_INT(0, web_preview_parse("kind=sensor&entity_id=sensor.t", &def, &theme));
    TEST_ASSERT_EQUAL_INT(KEY_THEME_RISO_PAPER, theme);                        /* default theme */
    TEST_ASSERT_EQUAL_INT(0, web_preview_parse("kind=none", &def, &theme));
    TEST_ASSERT_EQUAL_INT(KEY_NONE, def.kind);
}

static void test_parse_rejects(void) {
    TEST_ASSERT_EQUAL_INT(-1, web_preview_parse("kind=toaster&entity_id=light.a", &def, &theme));
    TEST_ASSERT_EQUAL_INT(-1, web_preview_parse("kind=light&entity_id=lock.front", &def, &theme));  /* wrong domain */
    TEST_ASSERT_EQUAL_INT(-1, web_preview_parse("kind=light", &def, &theme));                       /* no entity */
    TEST_ASSERT_EQUAL_INT(-1, web_preview_parse("kind=light&entity_id=light.a&theme=neon", &def, &theme));
    TEST_ASSERT_EQUAL_INT(-1, web_preview_parse("kind=light&entity_id=light.a&label=%ZZ", &def, &theme));
    TEST_ASSERT_EQUAL_INT(-1, web_preview_parse("kind=light&entity_id=light.a&label=%E2%82", &def, &theme)); /* cut UTF-8 */
    char longlabel[200] = "kind=light&entity_id=light.a&label=";
    for (int i = 0; i < 40; i++) strcat(longlabel, "W");
    TEST_ASSERT_EQUAL_INT(-1, web_preview_parse(longlabel, &def, &theme));                          /* too long */
    TEST_ASSERT_EQUAL_INT(-1, web_preview_parse(NULL, &def, &theme));
    TEST_ASSERT_EQUAL_INT(-1, web_preview_parse("kind=none", NULL, &theme));
    TEST_ASSERT_EQUAL_INT(-1, web_preview_parse("kind=none", &def, NULL));
}

/* The preview is exactly what the deck draws (before the deck's 180 degree turn). */
static void deck_draw(const key_def_t *d, const ha_state_t *s, const key_theme_t *th, key_image_t *out) {
    key_runtime_t rt;
    key_face_look_t lk;
    key_face_t f;
    memset(&rt, 0, sizeof rt);
    if (s != NULL) {
        rt.have_state = true;
        rt.state = *s;
    }
    key_view_face(d, &rt, 0, &lk);
    key_face_from_look(&lk, &f);
    key_face_render(out, th, &f);
}

static void test_render_matches_the_deck(void) {
    const key_theme_t *th = key_theme(KEY_THEME_NORTH_WOODS);
    ha_state_t on;
    memset(&on, 0, sizeof on);
    strcpy(on.state, "on");
    TEST_ASSERT_EQUAL_INT(0, web_preview_parse("kind=light&entity_id=light.porch&label=PORCH", &def, &theme));
    TEST_ASSERT_EQUAL_INT(0, web_preview_render(&def, &on, th, &a));
    deck_draw(&def, &on, th, &b);
    TEST_ASSERT_EQUAL_MEMORY(&b, &a, sizeof a);
    TEST_ASSERT_EQUAL_INT(0, web_preview_render(&def, NULL, th, &a));          /* no state yet */
    deck_draw(&def, NULL, th, &b);
    TEST_ASSERT_EQUAL_MEMORY(&b, &a, sizeof a);
    deck_draw(&def, &on, th, &b);
    TEST_ASSERT_NOT_EQUAL(0, memcmp(&a, &b, sizeof a));                        /* the state shows */
    /* Not rotated: the label sits at the bottom, as on the deck. */
    web_preview_render(&def, NULL, th, &a);
    int bottom = 0, top = 0;
    for (int y = 0; y < 72; y++)
        for (int x = 0; x < 72; x++) {
            rgb_t p = key_image_get(&a, x, y);
            rgb_t t = th->tile;
            rgb_t g = th->ground;
            bool ink = !(p.r == t.r && p.g == t.g && p.b == t.b) && !(p.r == g.r && p.g == g.g && p.b == g.b);
            if (ink && y >= 52) bottom++;
            if (ink && y < 6 && x >= 16 && x <= 55) top++;   /* skip the rounded corners */
        }
    TEST_ASSERT_TRUE(bottom > 10);
    TEST_ASSERT_EQUAL_INT(0, top);
    TEST_ASSERT_EQUAL_INT(-1, web_preview_render(NULL, NULL, th, &a));
    TEST_ASSERT_EQUAL_INT(-1, web_preview_render(&def, NULL, NULL, &a));
    TEST_ASSERT_EQUAL_INT(-1, web_preview_render(&def, NULL, th, NULL));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_parse);
    RUN_TEST(test_parse_rejects);
    RUN_TEST(test_render_matches_the_deck);
    return UNITY_END();
}
