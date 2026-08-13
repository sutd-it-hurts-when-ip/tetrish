#include "unity.h"
#include "tetrisbrain.h"

void setUp(void) {}
void tearDown(void) {}

static void apply_scripted_inputs(tb_game_t *game, const tb_input_t *inputs, int count)
{
    for (int i = 0; i < count; i++) {
        tb_apply_input(game, inputs[i]);
        tb_tick(game);
    }
}

static void test_fixed_seed_and_inputs_produce_identical_snapshot(void)
{
    // init 2 games with same seed
    tb_game_t game_a;
    tb_game_t game_b;
    tb_snapshot_t snap_a;
    tb_snapshot_t snap_b;

    // apply same inputs
    static const tb_input_t inputs[] = {
        TB_INPUT_NONE,
        TB_INPUT_LEFT,
        TB_INPUT_ROTATE_CW,
        TB_INPUT_SOFT_DROP,
        TB_INPUT_RIGHT,
        TB_INPUT_HARD_DROP,
        TB_INPUT_NONE,
        TB_INPUT_HOLD,
        TB_INPUT_LEFT,
        TB_INPUT_SOFT_DROP,
        TB_INPUT_ROTATE_CCW,
        TB_INPUT_NONE,
    };

    tb_game_init(&game_a, 42u);
    tb_game_init(&game_b, 42u);

    apply_scripted_inputs(&game_a, inputs, (int)(sizeof(inputs) / sizeof(inputs[0])));
    apply_scripted_inputs(&game_b, inputs, (int)(sizeof(inputs) / sizeof(inputs[0])));

    // grab snapshot after applied inputs
    tb_snapshot(&game_a, &snap_a);
    tb_snapshot(&game_b, &snap_b);

    // compare all fields to ensure they are the same
    TEST_ASSERT_EQUAL_UINT64(snap_a.tick, snap_b.tick);
    TEST_ASSERT_EQUAL_UINT32(snap_a.score, snap_b.score);
    TEST_ASSERT_EQUAL_UINT32(snap_a.lines_cleared, snap_b.lines_cleared);
    TEST_ASSERT_EQUAL_UINT32(snap_a.level, snap_b.level);
    TEST_ASSERT_EQUAL_UINT32(snap_a.game_over, snap_b.game_over);
    TEST_ASSERT_EQUAL_UINT8_ARRAY((const uint8_t *)snap_a.board, (const uint8_t *)snap_b.board, sizeof(snap_a.board));
    TEST_ASSERT_EQUAL_MEMORY(&snap_a.current, &snap_b.current, sizeof(snap_a.current));
    TEST_ASSERT_EQUAL_MEMORY(&snap_a.ghost, &snap_b.ghost, sizeof(snap_a.ghost));
    TEST_ASSERT_EQUAL_MEMORY(&snap_a.hold, &snap_b.hold, sizeof(snap_a.hold));
    TEST_ASSERT_EQUAL_UINT8_ARRAY(snap_a.next_pieces, snap_b.next_pieces, sizeof(snap_a.next_pieces));
    TEST_ASSERT_EQUAL_UINT8(snap_a.can_hold, snap_b.can_hold);
}

int main(void)
{
    // init Unity test runner
    UNITY_BEGIN();
    // run the test
    RUN_TEST(test_fixed_seed_and_inputs_produce_identical_snapshot);
    // return summary
    return UNITY_END();
}