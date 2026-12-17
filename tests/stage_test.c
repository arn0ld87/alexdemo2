#include "../src/stage.c"
#include <assert.h>
#include <stdio.h>

static void check(float t)
{
    Frame a, b;
    const Cast cast = stage(t, 2560, 1664, &a);
    float fields[sizeof a / sizeof(float)];
    memcpy(fields, &a, sizeof a);
    for (unsigned i = 0; i < sizeof fields / sizeof *fields; i++) assert(isfinite(fields[i]));
    assert(a.eye.w > 0 && a.lens.x > 0 && a.lens.y >= 0);
    assert(fabsf(simd_length(a.forward.xyz) - 1) < 1e-5f);
    assert(fabsf(simd_length(a.right.xyz) - 1) < 1e-5f);
    assert(fabsf(simd_dot(a.right.xyz, a.up.xyz)) < 1e-5f);
    assert(cast.warps >= 0 && cast.warps <= 1500);
    assert(!cast.warps || (cast.warp_segments >= 150 && cast.warp_segments <= 1500));
    assert(cast.wefts >= 0 && cast.wefts <= ROWS + 1);
    assert(!cast.wefts || (cast.weft_segments >= 1 && cast.weft_segments <= 3920));
    assert(a.weft.z >= 0 && a.weft.z + cast.wefts <= ROWS + 1);
    assert(a.cloth.x >= 0 && a.cloth.x <= ROWS);
    assert(cast.solos == 0 || cast.solos == 10 || cast.solos == 16);
    stage(LENGTH_SEC - t, 640, 480, &b);
    const Cast again = stage(t, 2560, 1664, &b);
    assert(!memcmp(&a, &b, sizeof a) && !memcmp(&cast, &again, sizeof cast));
}

int main(void)
{
    score_init();
    stage_init();
    for (int i = 0; i < VIEWS - 1; i++) {
        const float t = views[i].time;
        const View v = view_at(t);
        assert(simd_distance(v.eye, views[i].eye) < 1e-5f);
        assert(simd_distance(v.target, views[i].target) < 1e-5f);
        assert(v.focus == views[i].focus && v.focal == views[i].focal && v.aperture == views[i].aperture);
        check(nextafterf(t, -INFINITY));
        check(t);
        check(nextafterf(t, INFINITY));
    }
    for (int i = 0; i < score_length; i++) {
        check(nextafterf(score[i].time, -INFINITY));
        check(score[i].time);
        check(nextafterf(score[i].time, INFINITY));
    }
    for (int i = 0; i <= 7500; i++) check(i / 120.f);
    // A zero focus key means track the subject, never focus on the lens itself.
    Frame f;
    float focus = 0;
    for (int i = 0; i <= 240; i++) {
        const double t = 27.0 + i / 60.0;
        stage(t, 2560, 1664, &f);
        assert(f.lens.x > 18 && (!i || fabsf(f.lens.x - focus) < 2));
        if (t >= 28.125 && t < 28.75) assert(f.shot.x < -999);
        focus = f.lens.x;
    }
    for (float hit = FIRST_BEAT_SEC; hit < 32.5f; hit += 2 * BEAT_SEC) {
        assert(reed_light(hit) > reed_light(hit - .02f));
        assert(reed_light(hit) > reed_light(hit + .02f));
    }
    stage(37.5, 2560, 1664, &f);
    assert(f.shot.x > f.cloth.x);
    stage(nextafter(57.4, INFINITY), 2560, 1664, &f);
    assert(f.clock.x == APART_SEC);
    stage(nextafterf(APART_SEC, INFINITY), 2560, 1664, &f);
    assert(f.clock.x > APART_SEC);
    printf("stage: %d camera keys, %d events, 120 Hz sweep, seek and float boundaries\n", VIEWS - 1, score_length);
}
