// One primitive draws everything: the thread. Vertices place it along a curve, fragments light it as silk.
// config.h is prepended by the Makefile, the result is embedded as source text and compiled at start-up.
#include <metal_stdlib>
using namespace metal;

constant float TAU = 6.28318530718;

static float  sq(float x)     { return x * x; }
static float3 hash3(float n) { return fract(sin(n * float3(12.9898, 78.233, 37.719) + 0.17) * 43758.5453); }
static float  hash1(float n) { return fract(sin(n * 91.3458 + 0.31) * 47453.5453); }

// MARK: curves

struct Curve {
    float3 p;
    float  width = 0.17;        // half width in thread spacings
    float  top   = 1;           // 1 on the surface of the cloth, 0 below a crossing thread
    float  shine = 1;           // brightness of this thread
    float  swing = 0;           // amplitude of a string that vibrates too fast to see
};

// Strands of nine threads share most of their path, each thread strays a little, and all of them kink.
static float3 tangle(float i, float y, float t)
{
    const float  strand = floor(i / 9.0), q = y * 0.0105, calm = t * 0.045;
    const float3 a = hash3(strand), b = hash3(strand + 311.7), c = hash3(i + 0.5);
    float3 d = sin(q * (1.0 + 1.3 * a) + TAU * b + calm * (a - 0.5));
    d += 0.55 * sin(q * (2.6 + 1.9 * b) + TAU * a.yzx + calm * (b - 0.5) * 2.0);
    d += 0.22 * sin(q * (5.4 + 2.6 * a.zxy) + TAU * (b.zxy + 0.10 * c));
    d += 0.085 * sin(q * (8.0 + 6.0 * c) + TAU * c.yzx);
    return d;
}

static int over(int column, int row, const device uchar *draft)                         // is the warp on top?
{
    row = clamp(row, 0, ROWS - 1), column = clamp(column + COLUMNS / 2, 0, COLUMNS - 1);
    return draft[row * COLUMNS + column] & 1;
}

// Satin: the one crossing in five where a thread is bound. Its neighbours swell and nearly hide it.
static float bound(int column, int row, const device uchar *draft)
{
    return draft[clamp(row, 0, ROWS - 1) * COLUMNS + clamp(column + COLUMNS / 2, 0, COLUMNS - 1)] >> 1;
}
static float arch(float phase) { return sin(M_PI_F * fract(phase / 5)); }               // a float rises between two bound crossings

static float cloth_wave(float2 p, constant Frame &f)
{
    if (f.clock.x < 42.5) return 0;
    const float far   = f.wave.z * p.x * 0.9 + (p.y - 84) * 0.45;                       // runs from one side to the other
    const float front = f.wave.x * 170 - 150 - far;
    const float ring  = f.wave.y * 2.6 * sin(front * 0.075) * exp(-front * front * 0.00032);
    const float t     = f.wave.w;                                                       // folds hang still until 47.5 s
    const float folds = 3.0 * sin(p.x * 0.041 + p.y * 0.017 + 0.6 + 0.55 * t) + 2.7 * sin(p.y * 0.056 - p.x * 0.019 + 1.9 + 0.43 * t)
                      + 1.1 * sin(p.x * 0.087 - p.y * 0.031 + 0.4 - 0.61 * t) + 0.5 * sin(p.y * 0.121 + p.x * 0.047 + 0.8 * t);
    return ring + folds;
}

// After the jerk every thread is a straight line from one ring to another: a hyperboloid of two crossing families around
// the camera, with wider shells behind it. Unrolled, the families become the upper and the lower sheet of the shed.
static float3 hall(float spot, float sheet, float turn, float height, constant Frame &f)
{
    const float shell = min(floor(abs(spot) / 188.5), 3.0), wide = 1 + shell * (0.75 + 0.12 * shell), curl = f.hall.x;
    const float bend  = max(curl, 0.0005) / 60, grow = pow(wide * (sheet < 0 ? 0.94 : 1.0), curl), angle = spot * bend + turn * curl;
    return float3(sin(angle) / bend * grow, 0, sheet * (mix(height, 60 * grow, curl) + (cos(angle) - 1) / bend * grow));
}

static Curve warp_curve(int i, float y, constant Frame &f, const device uchar *draft)
{
    Curve       c;
    const float t = f.clock.x;
    const float spot = float(i) + 0.5;

    // The jerk runs through the threads as a front, from left to right in 0.35 s.
    float tension = f.clock.y;
    if (t >= JERK_SEC && t < 24) {
        const float x = t - JERK_SEC - 0.35 * (sin(spot / 60) * 0.5 + 0.5);
        tension = x < 0 ? 0.64 : JERK(x);
    }
    const float loose = tension < 1 ? pow(1 - tension, 1.12) : 0.4 * (1 - tension);
    c.p = float3(spot * mix(0.13, 1.0, smoothstep(0.05, 1.0, tension)), y, 0);

    // The shed: both halves of the warp open into a nave. Behind the fell they are closed by the cloth.
    const int   row   = int(f.cloth.x);
    const float now   = over(i, row, draft) * 2.0 - 1.0, before = row ? over(i, row - 1, draft) * 2.0 - 1.0 : now;
    const float sheet = mix(before, now, f.cloth.w);
    const float ahead = y - f.cloth.z;
    const float shape = f.cloth.z < -300 ? smoothstep(-150.0, 20.0, y) * (1 - smoothstep(60.0, 300.0, y))
                                         : saturate(ahead / 30) * (1 - smoothstep(50.0, 260.0, ahead));
    const float u = (y - f.hall.z) / (f.hall.w - f.hall.z);
    if (t >= JERK_SEC && f.cloth.z < -300) {
        const float  turn = f.hall.y * sheet, height = f.cloth.y * shape;
        const float3 line = mix(hall(spot, sheet, -turn, height, f), hall(spot, sheet, turn, height, f), u) + float3(0, y, 0);
        c.p = mix(c.p, line, t < 24 ? (tension - 0.64) / 0.36 : 1.0);
        // Close the shed around the first shot instead of swapping the
        // vault for an already woven surface on the downbeat.
        if (t > WEAVE_SEC) {
            // One slope travels from behind the lens to the fell. Blending the two heights would leave a step between them.
            const float close  = smoothstep(WEAVE_SEC, FIRST_BEAT_SEC, t);
            const float rise   = saturate((y - mix(-150.0, 1.0, close)) / mix(170.0, 30.0, close));
            const float opened = mix(smoothstep(0.0, 1.0, rise), rise, close) * (1 - smoothstep(mix(60.0, 51.0, close), mix(300.0, 261.0, close), y));
            c.p = float3(mix(c.p.x, spot, close), y, (c.p.z - sheet * height) * (1 - close) + sheet * f.cloth.y * opened);
        }
    } else
        c.p.z += sheet * f.cloth.y * shape;
    if (t < 24) c.p += loose * tangle(spot, y, t) * float3(64, 92, 40);
    c.width = mix(0.13, 0.50, smoothstep(27.6, 31.0, t));

    // Cloth: the warp dives under every weft that crosses on top.
    if (row > 0 && y > -0.6 && y < f.cloth.x) {
        const int   j = int(floor(y));
        const float a = over(i, j, draft), b = j + 1 < row ? over(i, j + 1, draft) : sheet * 0.5 + 0.5;
        c.top = mix(a, b, smoothstep(0.12, 0.88, y - float(j)));
        c.p.z += (c.top - 0.5) * 0.62;
        c.p.x += 0.05 * sin(y * 0.37 + spot * 2.4);
        const float satin = smoothstep(15.0, 17.0, y), tied = bound(i, int(round(y)), draft) * c.top;
        c.width = mix(0.50, mix(0.30, mix(0.66, 0.30, tied), c.top), satin);
        c.p.z  += satin * (0.06 * (hash1(spot * 2.7) - 0.5) + 0.20 * c.top * arch(2.0 * i + y + 1000) - 0.30 * tied);
        c.top  -= 0.55 * tied * satin;
    }
    c.p.z += cloth_wave(c.p.xy, f);

    // Plucked strings swing in the shape of their fundamental, and light runs along them. In the hall every shaft owns one fifth
    // of the circle: D A E B climb clockwise from the lower left, the sector at the bottom stays dark.
    const bool  vault  = t >= JERK_SEC && f.cloth.z < -300;
    const int   shafts = t < REVEAL_SEC ? 4 : 5;
    const float circle = fract((sheet > 0 ? spot / 60 : M_PI_F - spot / 60) / TAU - 0.6) * 5;
    const int   shaft  = vault ? int(circle) : ((i % shafts) + shafts) % shafts;
    for (int k = 0; k < 2; k++) {
        const float4 e = f.pluck[2 * shaft + k];
        if (e.x > 3) continue;
        if (vault) {
            const float within = abs(fract(circle) - 0.5) * 2, chosen = (1 - smoothstep(0.75, 1.0, within)) * (e.w > 0.5 ? step(0.5, hash1(spot * 5.1)) : 1.0);
            const float level  = e.y * chosen * mix(1.0, 0.4, smoothstep(26.5, 27.5, t));
            c.swing += level * exp(-e.x * 3.0) * 1.5 * sin(M_PI_F * saturate(u));
            c.shine += level * (2.6 * exp(-e.x * 3.4) + 9 * exp(-pow((y - f.eye.y - 10 - e.x * 520) / 60, 2.0)));
        } else if (t < JERK_SEC) {
            const float chosen = step(0.45, hash1(spot + 37 * e.w + 5 * floor(e.z * 9))) * exp(-pow((spot - e.z * 55) / 60, 2.0)) * 0.25;
            const float level  = e.y * exp(-e.x * 2.6) * chosen;
            c.swing += level * 1.9 * sin(M_PI_F * saturate((y - f.eye.y + 40) / 420)) * saturate(tension * 2 - 1);
            c.shine += level * (3.0 + 16 * exp(-pow((y - f.eye.y - 20 - e.x * 420) / 70, 2.0)));
        } else if (t > 30 && t < 42.5)
            c.shine += e.y * exp(-e.x * 5) * 0.5;
        else if (t > REVEAL_SEC)
            c.shine += e.y * exp(-e.x * 6) * 0.35;
    }
    if (vault && abs(spot) > 188.5) c.shine *= 1 - smoothstep(24.9, 25.8, t) * (1 - smoothstep(26.6, 27.3, t));
    const float own = hash1(spot * 1.31);                                               // no two threads catch the same light
    if (t < 31) c.shine *= mix(f.fill.w * (0.12 + 1.5 * own * own) * mix(1.0, vault && shaft == 4 ? 0.10 : 0.26, smoothstep(20.3, 21.6, t)), 1.0, smoothstep(27.6, 31.0, t));
    return c;
}

static Curve weft_curve(int row, float x, constant Frame &f, const device uchar *draft)
{
    Curve       c;
    const float weave = x - 0.5;
    const int   i     = int(floor(weave));
    const float a = 1 - over(i, row, draft), b = 1 - over(i + 1, row, draft);
    c.top   = mix(a, b, smoothstep(0.12, 0.88, weave - float(i)));
    c.width = 0.50;
    c.p     = float3(x, float(row) + 0.07 * sin(x * 0.21 + float(row) * 2.1), (c.top - 0.5) * 0.62);
    if (row >= 16) {
        const float tied = bound(int(round(weave)), row, draft) * c.top;
        c.width  = mix(0.30, mix(0.66, 0.30, tied), c.top);
        c.p.z   += 0.06 * (hash1(row * 3.1) - 0.5) + 0.20 * c.top * arch(weave + 3.0 * row + 1000) - 0.30 * tied;
        c.top   -= 0.55 * tied;
    }
    if (row >= int(f.cloth.x)) {                                                        // still in the air
        const float away = saturate((f.shot.x - float(row)) / 3);
        c.p.y = f.shot.x + away * 1.3 * sin(x * 0.043 + float(row) * 1.7);
        c.p.z = mix(c.p.z, 0.4 * sin(x * 0.11 + float(row)), away);
        c.top = mix(c.top, 1.0, away);
        c.shine = 1 + 0.8 * away;
    } else
        c.shine = 1 + f.shot.w * exp(-(f.cloth.x - 1 - float(row)) * 1.1);              // the fell glows
    c.p.z += cloth_wave(c.p.xy, f);
    return c;
}

// The first and last thread of the piece lives in front of the lens: three twisted plies (0 to 2), the blur of its vibration (3),
// stray fibres (4 to 9) and loose companions out of focus (10 to 15).
static Curve solo_curve(int n, float s, constant Frame &f)
{
    Curve        c;
    const float  t = f.clock.x, taut = f.solo.y;
    const float  deep = n < 10 ? 20.0 : n % 2 ? 22.0 + 7.0 * (n - 9) : 9.0 + 1.2 * (n - 9);
    const float  half_height = deep / f.eye.w, reach = half_height * f.size.z * 1.35;
    const float3 h = hash3(n * 3.7 + 1.1);
    float x = (s * 2 - 1) * reach, y, z = 0;
    if (n < 10) {
        const float slack = 0.17 * sin(s * 6.1 + 0.5 + 0.13 * t) + 0.10 * sin(s * 12.6 + 2.1 - 0.17 * t) + 0.012 * sin(s * 47.0 + 0.4 * t);
        const float ring  = sin(f.loops.x * M_PI_F * s), thick = half_height * mix(0.0150, 0.0085, taut);
        const float shake = f.loops.y * cos(f.loops.z) * ring;
        y = mix(slack * half_height + 0.05 * half_height * shake, n == 3 ? 0.0 : 0.12 * half_height * shake, taut);
        z = (1 - taut) * (3.4 * sin(s * 5.2 + 0.9 + 0.1 * t) + 1.1 * sin(s * 11.3 + 0.3));
        c.shine = f.solo.x;
        c.width = thick * 0.45;
        if (n < 3) {
            const float turn = TAU * (s * mix(21.0, 27.0, taut) + n / 3.0);
            y += thick * 0.50 * cos(turn), z -= thick * 0.50 * sin(turn);
        } else if (n == 3) {
            c.swing  = f.loops.y * 0.12 * half_height * abs(ring);
            c.shine *= taut * 1.1 * smoothstep(0.02, 0.2, f.loops.y);
        } else {
            const float away = thick * (0.9 + 5.0 * (1 - 0.6 * taut) * pow(saturate(sin(s * (9 + 9 * h.x) + TAU * h.y)), 3.0)), turn = TAU * (s * (5 + 6 * h.z) + h.x);
            y += away * cos(turn), z -= away * sin(turn);
            c.width  = half_height * 0.0011;
            c.shine *= 0.8;
        }
    } else {
        const float lean = (h.x - 0.5) * 2.2;
        y = half_height * ((h.y - 0.5) * 1.5 + lean * (s - 0.5) + 0.24 * sin(s * (3 + 4 * h.z) + TAU * h.x + 0.21 * t * (h.y - 0.3)));
        z = 3 * sin(s * 4 + TAU * h.y);
        c.width = 0.11 + 0.02 * h.z;
        c.shine = f.loops.w * (0.5 + 0.5 * sin(t * 0.8 + n * 1.9)) * 1.4;
    }
    c.p = f.eye.xyz + f.right.xyz * x + f.up.xyz * y + f.forward.xyz * (deep + z);
    return c;
}

// MARK: vertices and silk

struct Thread {
    float4 position [[position]];
    float3 world;
    float3 tangent;
    float  across;              // -1 to 1 over the drawn width
    float  along;               // length in world units
    float  sharp;               // real half width divided by the drawn half width
    float  cover;               // opacity
    float  top;
    float  shine;
    float  swing;               // share of the blur that comes from vibration
    float  screen;              // horizontal place in the picture, -1 to 1
    float3 light;               // color of a blurred thread
    uint   kind [[flat]];
    uint   number [[flat]];
};

static Curve curve(uint kind, int n, float s, constant Frame &f, const device uchar *draft)
{
    if (kind == WARP) return warp_curve(n, mix(f.warp.y, f.warp.z, pow(s, f.warp.w)), f, draft);
    if (kind == WEFT) {
        const bool air = n >= int(f.cloth.x);
        return weft_curve(n, air ? mix(f.shot.y, f.shot.z, s) : mix(f.weft.x, f.weft.y, s), f, draft);
    }
    return solo_curve(n, s, f);
}

// Light on a bundle of fibres: a narrow white reflection on the mirror cone, a wide one tinted by the dye that went
// through the fibre, and light that shines through from behind.
static float3 silk(float3 n, float3 t, float3 v, float3 l, float3 dye, float wider)
{
    const float in = clamp(dot(t, l), -1.0, 1.0), out = clamp(dot(t, v), -1.0, 1.0);
    const float half_angle = 0.5 * (asin(in) + asin(out));
    const float lit    = saturate(dot(n, l) * 0.85 + 0.15), round = sqrt(saturate(1 - in * in));
    const float narrow = exp(-sq((half_angle + 0.035) / (0.085 + wider))), wide = exp(-sq((half_angle - 0.05) / (0.27 + wider)));
    const float behind = saturate(-dot(l, v)), facing = saturate(dot(n, normalize(l + v))), spot = facing * facing * facing;
    const float red    = smoothstep(0.3, 0.7, dye.r - dye.g);                            // dyed silk keeps its color in the highlight
    return round * (mix(float3(1.0, 0.97, 0.92), dye * 1.6 + 0.10 - 0.07 * red, 0.62 + 0.24 * red) * (narrow * spot * spot * 1.25)
                    + dye * (wide * lit * (0.35 + 0.9 * spot * spot) + lit * 0.11)) + dye * dye * (sq(sq(behind)) * behind * 0.7);
}

static float filament(Thread in)                                                           // which filament of the twisted bundle
{
    return (asin(clamp(in.across, -1.0, 1.0)) / M_PI_F + 0.5) * 7 + in.along * (in.kind == SOLO ? 0.55 : 0.42) + float(in.number) * 0.37;
}

static float3 shade(Thread in, constant Frame &f, float3 n, float3 t, float3 side, float pixel)      // pixel: its size in filaments
{
    const float3 v = normalize(f.eye.xyz - in.world);

    // Filaments: the thread is a twisted bundle. They fade out when they get smaller than a pixel.
    const float detail = saturate(1.5 - 3.6 * pixel), strand = filament(in), raised = fract(strand) - 0.5;
    const float within = raised * (1 - smoothstep(0.5 - clamp(pixel, 0.02, 0.4), 0.5, abs(raised))), which = hash1(floor(strand) + float(in.number) * 7.0);
    n = normalize(n + side * within * 1.1 * detail);
    t = normalize(t + side * (0.16 + 0.10 * (which - 0.5)) * detail + n * 0.05 * (which - 0.5) * detail);
    const float crease = 1 - 0.55 * detail * smoothstep(0.28, 0.5, abs(raised)), pair = in.kind == SOLO || f.clock.x < 28 ? 0.0 : (1 - smoothstep(0.0, 0.5, detail));
    const float half_of = in.across + (in.across < 0 ? 0.5 : -0.5);                     // from afar every thread is a pair of finer ones
    n = normalize(n + side * half_of * 1.5 * pair);

    const float3 raw   = float3(0.80, 0.81, 0.80), ivory = float3(0.93, 0.83, 0.66);
    const float3 dye   = in.kind == WEFT ? float3(0.80, 0.045, 0.030) : in.kind == SOLO ? mix(raw, ivory, 0.25) : mix(raw, ivory, f.clock.z);
    const float  depth = mix(0.10, 1.0, smoothstep(0.05, 0.75, in.top)) * crease * (1 - 0.6 * pair * smoothstep(0.30, 0.5, abs(half_of))) * (0.86 + 0.28 * which * detail);

    float3 color = 0;
    for (int i = 0; i < 2; i++) {
        if (f.lamp[i].w <= 0) continue;  // an inactive lamp has zero cone width
        const float3 d = f.lamp[i].xyz - in.world;
        const float  r2 = dot(d, d);
        const float3 l = d / sqrt(r2);
        const float  cone = smoothstep(f.aim[i].w - f.glow[i].w, f.aim[i].w + 0.3 * f.glow[i].w, dot(-l, f.aim[i].xyz));
        const float4 m = f.mask[i];                                                     // a strip along the fell, or a window on one letter
        const float  off = (m.x < 1.5 ? in.world.y : in.world.x) - m.y, strip = m.x < 0.5 ? 1.0 : exp(-pow(abs(off) / (off < 0 ? m.z : m.w), m.x < 1.5 ? 1.6 : 6.0));
        color += silk(n, t, v, l, dye, f.weft.w) * f.glow[i].rgb * (f.lamp[i].w / r2 * cone * strip);
    }
    color += f.fill.rgb * dye * (0.6 + 0.4 * n.z);
    if (in.kind == SOLO) {                                                              // its own light: the glint that travels along
        const float3 l = normalize(f.up.xyz * 0.8 - f.forward.xyz * 0.5 + f.right.xyz * 0.15);
        const float  g = (in.screen - f.solo.z) / 0.17;
        const float3 base = silk(n, t, v, l, dye, 0);
        color  = base * (in.number < 4106 ? mix(0.10, 1.15, f.solo.y) + 2.8 * f.solo.w * exp(-g * g) : 0.55) * mix(float3(0.92, 0.96, 1.0), float3(1.0, 0.93, 0.82), f.solo.y);
    }
    if (in.kind == WEFT) color += float3(1.0, 0.16, 0.05) * (in.shine - 1) * 0.06 * crease;
    return color * depth * in.shine;
}

static void frame_of(Thread in, constant Frame &f, thread float3 &t, thread float3 &side, thread float3 &face)
{
    const float3 v = normalize(f.eye.xyz - in.world);
    t    = normalize(in.tangent);
    side = normalize(cross(v, t));
    if (dot(side, f.right.xyz + 0.7 * f.up.xyz) < 0) side = -side;
    face = normalize(cross(t, side));
    if (dot(face, v) < 0) face = -face;
}

vertex Thread thread_vertex(uint id [[vertex_id]], uint instance [[instance_id]], constant Frame &f [[buffer(0)]],
                            constant Pass &pass [[buffer(1)]], const device uchar *draft [[buffer(2)]])
{
    Thread out;
    out.position = float4(NAN);
    out.kind     = pass.kind;
    out.light    = 0;
    const int   n = pass.kind == WARP ? int(f.warp.x) + int(instance) : pass.kind == WEFT ? int(f.weft.z) + int(instance) : int(instance);
    const float s = float(id >> 1) / float(pass.segments), step = 0.5 / float(pass.segments);
    out.number = uint(n + 4096);
    if (pass.kind == WEFT && n >= int(f.cloth.x) && f.shot.x < -999) return out;

    const Curve  c = curve(pass.kind, n, s, f, draft);
    const float3 front = curve(pass.kind, n, s + step, f, draft).p;
    const float3 q = c.p - f.eye.xyz;
    const float  depth = dot(q, f.forward.xyz);
    if (depth < 1.5) return out;
    float clear = pass.kind == SOLO ? smoothstep(0.0, 0.25, c.shine) : f.clock.x < JERK_SEC ? smoothstep(9.0, 24.0, depth) : smoothstep(4.0, 12.0, depth);   // nothing touches the lens
    if (pass.kind == WARP && f.clock.x < 24) clear *= smoothstep(0.0, 0.05, s) * (1 - smoothstep(0.9, 1.0, s));
    if (c.shine < 0.002) return out;

    const float3 tangent = normalize(front - c.p + 1e-6);
    const float  pixels  = f.eye.w * f.size.y * 0.5 / depth;                             // per world unit at this depth
    const float2 center  = float2(dot(q, f.right.xyz), dot(q, f.up.xyz)) * f.eye.w / depth;
    const float3 moved   = q + tangent * depth * 0.01;
    const float2 ahead   = float2(dot(moved, f.right.xyz), dot(moved, f.up.xyz)) * f.eye.w / dot(moved, f.forward.xyz);
    const float2 run     = ahead - center;
    const float2 side    = length(run) > 1e-6 ? normalize(float2(-run.y, run.x)) : float2(0, 1);

    const float real   = c.width * pixels, half_width = max(real, f.lens.z);
    const float soft   = min(f.lens.y * (depth > f.lens.x ? f.lens.w : 1.0) * abs(depth - f.lens.x) / depth, f.size.y * 0.030);    // circle of confusion
    const float swing  = c.swing * pixels * (pass.kind == WARP ? abs(side.x) : 1.0);
    const float blur   = soft + swing;
    // Reflect the domain here to retain tiny positive weights near the keep > 0 branch.
    const float crowd  = pass.kind == WARP && f.clock.x < JERK_SEC ? smoothstep(1.5, 4.0, soft) * smoothstep(-16.0, -6.0, -half_width) : 0.0;
    const float keep   = n % 4 == 0 ? 1 + 0.6 * crowd : 1 - crowd;
    const float fade   = smoothstep(0.12, 0.42, blur / (half_width + (f.clock.x < JERK_SEC ? 4.0 : 1.5)));

    const float drawn = pass.blurred ? (fade > 0 && keep > 0 ? half_width + blur : 0.01) : fade >= 1 ? 0.0 : (half_width + 0.5 - fade * mix(min(blur, half_width), half_width, swing / (blur + 1e-4))) * smoothstep(0.0, 0.6, clear);
    const float sign  = id & 1 ? 1.0 : -1.0;
    const float2 place = center + side * sign * drawn * 2 / f.size.y;
    out.position = float4(place.x / f.size.z * depth, place.y * depth, 0.5, depth);                          // reversed depth: near / distance
    // A blurred thread lies in front of its own sharp core, and the more blurred it is, the further it keeps from the sharp ones.
    if (pass.blurred) out.position.z *= 1.006 + (f.clock.x > 27.5 ? 0.0 : depth < f.lens.x ? 0.016 : -0.008) * max(soft - 4, 0.0);
    out.world    = c.p;
    out.tangent  = tangent;
    out.across   = sign * (pass.blurred ? 1.0 : (half_width + 0.5) / half_width);
    out.along    = pass.kind == WARP ? c.p.y : pass.kind == WEFT ? c.p.x : s * 60;
    out.sharp    = pass.blurred ? half_width / drawn : 0;
    out.cover    = (pass.blurred ? fade * keep * clear : 1.0) * min(real / half_width, 1.0);
    out.top      = c.top;
    out.shine    = c.shine;
    out.swing    = swing / (blur + 1e-4);
    out.screen   = center.x / f.size.z;
    if (pass.blurred && out.cover > 0) {
        Thread middle = out;
        middle.across = 0;
        float3 t, along, face;
        frame_of(middle, f, t, along, face);
        const float3 lean = along * 0.55;
        out.light = 0.5 * (shade(middle, f, normalize(face + lean), t, along, 1) + shade(middle, f, normalize(face - lean), t, along, 1));
    }
    return out;
}

fragment float4 sharp_fragment(Thread in [[stage_in]], constant Frame &f [[buffer(0)]])
{
    float3 t, side, face;
    frame_of(in, f, t, side, face);
    const float u = clamp(in.across, -1.0, 1.0);
    const float3 n = normalize(side * u + face * sqrt(1 - u * u * 0.96));
    return float4(shade(in, f, n, t, side, fwidth(filament(in))) * mix(1.0, sqrt(1 - u * u * 0.9), 0.5) * in.cover, 1);
}

fragment float4 blurred_fragment(Thread in [[stage_in]])
{
    const float u = abs(in.across), k = in.sharp, round = sqrt(saturate(1 - u * u));
    const float rim = max(0.0, 2 * k - 1);
    // A pinched strip (drawn = 0.01) can interpolate k > 1 into
    // adjacent triangles. There the old ramp was increasing, not falling.
    const float edge = rim < 1 ? 1 - smoothstep(rim, 1.0, u) :
                       rim > 1 ? smoothstep(1.0, rim, u) : float(u < 1);
    const float lens   = mix(round * min(1.0, 1.27 * k / (1 - k + 0.15)), edge, smoothstep(0.35, 0.8, k));
    const float string = min(1.0, 0.8 * k / (round + 0.12)) * (1 - smoothstep(0.93, 1.0, u));  // a string lingers at its turning points
    const float alpha  = mix(lens, string, in.swing) * in.cover * mix(1.0, smoothstep(0.1, 0.6, in.top), (1 - smoothstep(0.5, 0.9, k)));
    return float4(in.light, 1) * alpha;
}

// MARK: lint, drifting in the beam

struct Speck { float4 position [[position]]; float2 uv; float3 color; };

vertex Speck lint_vertex(uint id [[vertex_id]], uint instance [[instance_id]], constant Frame &f [[buffer(0)]])
{
    Speck out;
    const float  t = f.clock.x;
    const float3 h = hash3(instance + 0.5), g = hash3(instance + 977.1);
    const float  depth = 6 + 70 * h.z * h.z;
    float2 p = float2(fract(h.x + t * 0.006 * (g.x - 0.5) + 0.01 * sin(t * 0.3 + TAU * g.y)), fract(h.y - t * 0.005 * (0.4 + g.z) + 0.012 * sin(t * 0.23 + TAU * g.x)));
    p = p * 2.3 - 1.15;
    const float soft = f.lens.y * abs(depth - f.lens.x) / depth * 0.55, size = max(1.1 + 30 / depth * 0.5, soft);
    const float2 corner = float2(id & 1, id >> 1) * 2 - 1;
    out.position = float4((p + corner * size * 2 / f.size.xy) * depth, 0.5, depth);
    out.uv       = corner;
    const float beam = exp(-dot(p, p) * 1.1) * (0.4 + 0.6 * sin(t * (0.4 + g.x) + TAU * g.y));
    out.color = float3(1.0, 0.95, 0.88) * beam * smoothstep(0.6, 4.0, t) * (1 - smoothstep(38.0, 45.0, t)) * min(0.16, 1.1 / (size * size));
    return out;
}

fragment float4 lint_fragment(Speck in [[stage_in]])
{
    const float r = length(in.uv);
    return float4(in.color * (1 - smoothstep(0.75, 1.0, r)) * (0.75 + 0.5 * r), 0);
}

// MARK: lens and film

struct Raster { float4 position [[position]]; float2 uv; };

vertex Raster screen_vertex(uint id [[vertex_id]])
{
    const float2 corner = float2((id << 1) & 2, id & 2);                                 // one triangle that covers the target
    return { float4(corner.x * 2 - 1, 1 - corner.y * 2, 0, 1), corner };
}

constexpr sampler linear_clamp(filter::linear, address::clamp_to_edge);

fragment float4 down_fragment(Raster in [[stage_in]], texture2d<float> source [[texture(0)]])
{
    const float2 d = 1.0 / float2(source.get_width(), source.get_height());
    float4 sum = source.sample(linear_clamp, in.uv) * 4;
    sum += source.sample(linear_clamp, in.uv + d * float2(-1, -1)) + source.sample(linear_clamp, in.uv + d * float2(1, -1));
    sum += source.sample(linear_clamp, in.uv + d * float2(-1, 1)) + source.sample(linear_clamp, in.uv + d * float2(1, 1));
    return min(sum / 8, 60.0);
}

fragment float4 up_fragment(Raster in [[stage_in]], texture2d<float> source [[texture(0)]])
{
    const float2 d = 1.0 / float2(source.get_width(), source.get_height());
    float4 sum = 0;
    for (int y = -1; y <= 1; y++)
        for (int x = -1; x <= 1; x++) sum += source.sample(linear_clamp, in.uv + d * float2(x, y)) * float((2 - abs(x)) * (2 - abs(y)));
    return sum / 16;
}

// Catmull-Rom from five bilinear samples, weighted so that highlights do not ring.
static float3 upscale(texture2d<float> source, float2 uv)
{
    const float2 size = float2(source.get_width(), source.get_height()), p = uv * size, c = floor(p - 0.5) + 0.5, x = p - c;
    const float2 w0 = x * (-0.5 + x * (1 - 0.5 * x)), w1 = 1 + x * x * (-2.5 + 1.5 * x), w2 = x * (0.5 + x * (2 - 1.5 * x)), w3 = x * x * (-0.5 + 0.5 * x);
    const float2 w12 = w1 + w2, a = (c - 1) / size, b = (c + w2 / w12) / size, d = (c + 2) / size;
    float4 sum = 0;
    const float2 at[5] = { float2(b.x, a.y), float2(a.x, b.y), b, float2(d.x, b.y), float2(b.x, d.y) };
    const float  w[5]  = { w12.x * w0.y, w0.x * w12.y, w12.x * w12.y, w3.x * w12.y, w12.x * w3.y };
    for (int i = 0; i < 5; i++) {
        const float3 s = source.sample(linear_clamp, at[i]).rgb;
        const float  k = w[i] / (1 + max3(s.r, s.g, s.b));
        sum += float4(s, 1) * k;
    }
    return max(sum.rgb / sum.a, 0.0);
}

static float noise(float3 p)
{
    p = fract(p * float3(0.1031, 0.1030, 0.0973));
    p += dot(p, p.yzx + 33.33);
    return fract((p.x + p.y) * p.z);
}

fragment float4 film_fragment(Raster in [[stage_in]], constant Frame &f [[buffer(0)]], texture2d<float> picture [[texture(0)]],
                              texture2d<float> halo [[texture(1)]], texture2d<float> soft [[texture(2)]],
                              texture2d<float> softer [[texture(3)]], texture2d<float> front [[texture(4)]])
{
    const float  t = f.clock.x;
    float3 color = upscale(picture, in.uv);
    color = mix(color, halo.sample(linear_clamp, in.uv).rgb, 0.045);
    if (t > APART_SEC) {                                                                      // the word dissolves, the last thread is in focus
        const float melt = smoothstep(57.45, 58.5, t) * 2;
        color = mix(color, soft.sample(linear_clamp, in.uv).rgb / 5, saturate(melt));
        color = mix(color, softer.sample(linear_clamp, in.uv).rgb / 2, saturate(melt - 1));
        const float4 last = front.sample(linear_clamp, in.uv);
        color = color * (1 - saturate(last.a) * saturate(f.solo.x)) + last.rgb;
    }
    const float2 edge = (in.uv * 2 - 1) * float2(1.0, 0.85);
    color *= 1 - 0.42 * smoothstep(0.35, 1.9, dot(edge, edge));

    // Film curve. Light above white of the desktop is kept for the resolution.
    const float white = mix(1.0, f.clock.w, smoothstep(REVEAL_FROM, REVEAL_TO, t));
    color = white * (1 - exp(-color * (0.85 + 0.35 * color / (color + 0.35)) / white));
    color *= f.size.w * smoothstep(0.0, 0.4, t);

    // Grain and dither in display gamma.
    const float3 seed  = float3(in.position.xy, fract(t * 0.5) * 120);
    const float  grain = noise(seed) + noise(seed + 17.3) - 1, light = dot(color, float3(0.26, 0.68, 0.06));
    color = pow(max(pow(max(color, 0.0), 1 / 2.2) + grain * (1.0 / 1023 + 0.011 * smoothstep(0.0, 0.05, light) * (1 - 0.6 * saturate(light))), 0.0), 2.2);
    return float4(min(color, f.clock.w), 1);
}
