/* gl.c - compiles wallpaper shaders and draws them fullscreen (OpenGL ES 2.0).
 *
 * A shader is prelude.glsl + body + epilogue.glsl. Custom files can also be
 * Shadertoy-style (mainImage(out vec4, in vec2)), which gets a small adapter.
 * When the shader renders below full resolution, it draws into a smaller
 * texture that is then stretched over the surface. */
#include "lw.h"
#include "builtin_shaders.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

struct Shader {
    GLuint prog;
    GLint u_res, u_phase, u_time, u_mouse, u_click, u_click_age, u_mouse_on, u_breath;
};

static const char *kVS =
    "attribute vec2 p;\n"
    "varying vec2 uv;\n"
    "void main() { uv = p * 0.5 + 0.5; gl_Position = vec4(p, 0.0, 1.0); }\n";

static const char *kShadertoy =
    "#define iResolution vec3(res, 1.0)\n"
    "#define iTime time\n"
    "#define iTimeDelta 0.0\n"
    "#define iFrame 0\n"
    "#define iMouse vec4(mouse.x, res.y - mouse.y, click.x, res.y - click.y)\n";

/* A .hlsl file written for the Windows version: its common names in GLSL, the
   mirror of the GLSL names the Windows version accepts (src_shader.c kPrefix).
   mul(a, b) is (b) * (a): GLSL fills matrices column by column where HLSL
   fills them row by row, so the same constructor gives the transpose, and the
   swapped product is exactly HLSL's. */
static const char *kHlslNames =
    "#define float2 vec2\n#define float3 vec3\n#define float4 vec4\n"
    "#define float2x2 mat2\n#define float3x3 mat3\n#define float4x4 mat4\n"
    "#define int2 ivec2\n#define int3 ivec3\n#define int4 ivec4\n"
    "#define bool2 bvec2\n#define bool3 bvec3\n#define bool4 bvec4\n"
    "#define frac fract\n#define lerp mix\n#define rsqrt inversesqrt\n"
    "#define saturate(x) clamp(x, 0.0, 1.0)\n"
    "#define atan2(y, x) atan(y, x)\n"
    "#define fmod(x, y) ((x) - (y) * floor(abs((x) / (y))) * sign((x) / (y)))\n"
    "#define mul(a, b) ((b) * (a))\n"
    "#define static\n";

/* HLSL's casts, "(float)x", don't exist in GLSL: each becomes "float(x)", which
   is as long, so it is done in place. */
static bool word(char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }
static char *spaces(char *p) { return p + strspn(p, " \t\r\n"); }

/* p is at "(float2)": its ')', if a value follows; else NULL. */
static char *cast_end(char *p)
{
    static const char *const types[] = {"float", "int", "uint", "bool"};
    if (*p != '(') return NULL;
    p = spaces(p + 1);
    for (size_t i = 0; i < sizeof types / sizeof *types; i++) {
        size_t n = strlen(types[i]);
        if (strncmp(p, types[i], n)) continue;
        char *q = p + n;
        q += strspn(q, "1234x");
        q = spaces(q);
        if (*q != ')') continue;
        char next = *spaces(q + 1);
        return word(next) || (next && strchr("(.-+!~", next)) ? q : NULL;
    }
    return NULL;
}

static char *past_brackets(char *p)
{
    int depth = 0;
    for (; *p; p++) {
        if (*p == '(' || *p == '[') depth++;
        else if ((*p == ')' || *p == ']') && !--depth) return p + 1;
    }
    return p;
}

/* Where the value that a cast at p applies to ends: x, -x, f(x).y[2], (a + b), another cast. */
static char *value_end(char *p)
{
    char *c;
    p = spaces(p);
    p += strspn(p, "-+!~ ");
    while ((c = cast_end(p))) { p = spaces(c + 1); p += strspn(p, "-+!~ "); }
    if (*p == '(') p = past_brackets(p);
    else while (word(*p) || *p == '.') p++;
    for (;;) {
        if (*p == '(' || *p == '[') p = past_brackets(p);
        else if (*p == '.') { p++; while (word(*p)) p++; }
        else return p;
    }
}

static void hlsl_casts(char *p)
{
    while (*p) {
        char *c, *end;
        if (p[0] == '/' && p[1] == '/') p += strcspn(p, "\n");
        else if (p[0] == '/' && p[1] == '*') { end = strstr(p + 2, "*/"); p = end ? end + 2 : p + strlen(p); }
        else if ((c = cast_end(p))) {
            end = value_end(c + 1);
            *c = '(';
            memmove(p, p + 1, (size_t)(end - p - 1));
            end[-1] = ')';
        } else p++;
    }
}

static const char *kShadertoyMain =
    "\nvec4 ps_main(vec2 pos)\n"
    "{\n"
    "    vec4 c = vec4(0.0);\n"
    "    mainImage(c, vec2(pos.x, res.y - pos.y));\n"
    "    return vec4(clamp(c.rgb, 0.0, 1.0), 1.0);\n"
    "}\n";

/* Coordinates across a whole screen: "mediump" is a 16-bit number on phones,
   too coarse to tell neighbouring pixels of a large picture apart. */
#define PRECISION \
    "#ifdef GL_FRAGMENT_PRECISION_HIGH\n" \
    "precision highp float;\n" \
    "#else\n" \
    "precision mediump float;\n" \
    "#endif\n"

static GLuint quad_vbo;
static char build_log[2048]; /* what the compiler said last */
static char why[300];

/* The compiler's first error as "line 12: 'foo' undeclared". Drivers write it
   their own way: "0:12(5): error: …" (Mesa), "0(12) : error C1008: …" (NVIDIA),
   "ERROR: 0:12: …" (others). above: the lines before the file's own text;
   lines: how many it has. */
static void why_set(int above, int lines)
{
    const char *e = strcasestr(build_log, "error"), *from = e ? e : build_log;
    while (from > build_log && from[-1] != '\n') from--;
    const char *p = from + strcspn(from, "0123456789\n");
    int line = 0;
    p += strspn(p, "0123456789"); /* which piece of source: always the first */
    if (*p == ':' || *p == '(') {
        line = atoi(++p);
        p += strspn(p, "0123456789");
    }
    if (!line) p = from;
    if (e && e >= p) p = e + strcspn(e, ":\n"); /* the text comes after "error" and its code */
    p += strspn(p, ": )");
    int n = (int)strcspn(p, "\r\n");
    line -= above;
    if (line > 0 && line <= lines) snprintf(why, sizeof why, "line %d: %.*s", line, n, p);
    else if (lines && line > lines) snprintf(why, sizeof why, "after the last line: %.*s", n, p); /* a missing } or ; */
    else snprintf(why, sizeof why, "%.*s", n, p);
}

const char *shader_why(void) { return why; }

static int count_lines(const char *s)
{
    int n = 0;
    for (; *s; s++) n += *s == '\n';
    return n;
}

static GLuint compile(GLenum type, const char *const *parts, int n)
{
    GLuint s = glCreateShader(type);
    glShaderSource(s, n, parts, NULL);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        glGetShaderInfoLog(s, sizeof build_log, NULL, build_log);
        lw_log("shader compile error:\n%s", build_log);
        glDeleteShader(s);
        return 0;
    }
    return s;
}

static GLuint link_program(const char *const *fs_parts, int n)
{
    GLuint vs = compile(GL_VERTEX_SHADER, &kVS, 1);
    GLuint fs = compile(GL_FRAGMENT_SHADER, fs_parts, n);
    if (!vs || !fs) {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        return 0;
    }
    GLuint p = glCreateProgram();
    glAttachShader(p, vs);
    glAttachShader(p, fs);
    glBindAttribLocation(p, 0, "p");
    glLinkProgram(p);
    glDeleteShader(vs);
    glDeleteShader(fs);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        glGetProgramInfoLog(p, sizeof build_log, NULL, build_log);
        lw_log("shader link error:\n%s", build_log);
        glDeleteProgram(p);
        return 0;
    }
    return p;
}

static void quad(void)
{
    if (!quad_vbo) {
        static const float tri[] = {-1, -1, 3, -1, -1, 3}; /* one triangle covers the screen */
        glGenBuffers(1, &quad_vbo);
        glBindBuffer(GL_ARRAY_BUFFER, quad_vbo);
        glBufferData(GL_ARRAY_BUFFER, sizeof tri, tri, GL_STATIC_DRAW);
    }
    glBindBuffer(GL_ARRAY_BUFFER, quad_vbo);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, 0);
    glDrawArrays(GL_TRIANGLES, 0, 3);
}

GLuint pass_program(const char *fs)
{
    static const char *const precision = PRECISION;
    /* #extension lines must come before anything else */
    const char *body = strncmp(fs, "#extension", 10) ? fs : strchr(fs, '\n') + 1;
    char head[128];
    snprintf(head, sizeof head, "%.*s", (int)(body - fs), fs);
    const char *parts[] = {head, precision, body};
    return link_program(parts, 3);
}
void pass_draw(void) { quad(); }

static char *read_file(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n < 0 || n > (1 << 20)) { fclose(f); return NULL; }
    char *s = malloc((size_t)n + 1);
    if (s && fread(s, 1, (size_t)n, f) != (size_t)n) { free(s); s = NULL; }
    if (s) s[n] = 0;
    fclose(f);
    return s;
}

Shader *shader_load(const char *id)
{
    const Builtin *b = builtin_find(id);
    char *custom = NULL;
    const char *parts[6];
    int n = 0, own = 1; /* own: which part is the file itself */
    bool toy = false;
    parts[n++] = SRC_PRELUDE;
    if (b) {
        parts[n++] = b->src;
    } else {
        custom = read_file(id);
        if (!custom) {
            snprintf(why, sizeof why, access(id, R_OK) ? "the file can't be found or read" : "the file is larger than 1 MB");
            lw_log("can't read shader %s", id);
            return NULL;
        }
        toy = strstr(custom, "mainImage") != NULL;
        size_t end = strlen(id);
        bool hlsl = (end > 5 && !strcasecmp(id + end - 5, ".hlsl")) || (end > 3 && !strcasecmp(id + end - 3, ".fx"));
        if (toy) {
            parts[n++] = kShadertoy;
            if (hlsl) { parts[n++] = kHlslNames; hlsl_casts(custom); }
            own = n;
            parts[n++] = custom;
            parts[n++] = kShadertoyMain;
        } else {
            parts[n++] = custom;
        }
    }
    parts[n++] = SRC_EPILOGUE;
    /* As one text, so every driver counts the lines the same way. */
    size_t len = 1;
    for (int i = 0; i < n; i++) len += strlen(parts[i]);
    char *all = calloc(1, len), *at = all;
    int above = 0;
    for (int i = 0; all && i < n; i++) {
        if (i < own) above += count_lines(parts[i]);
        at = stpcpy(at, parts[i]);
    }
    build_log[0] = 0;
    GLuint p = all ? link_program((const char *const *)&all, 1) : 0;
    free(all);
    if (!p && custom && !toy) snprintf(why, sizeof why, "the file has no mainImage function (see the custom shader guide)");
    else if (!p) why_set(above, custom ? count_lines(custom) + 1 : 0);
    free(custom);
    if (!p) return NULL;
    Shader *s = calloc(1, sizeof *s);
    s->prog = p;
    s->u_res = glGetUniformLocation(p, "res");
    s->u_phase = glGetUniformLocation(p, "phase");
    s->u_time = glGetUniformLocation(p, "time");
    s->u_mouse = glGetUniformLocation(p, "mouse");
    s->u_click = glGetUniformLocation(p, "click");
    s->u_click_age = glGetUniformLocation(p, "click_age");
    s->u_mouse_on = glGetUniformLocation(p, "mouse_on");
    s->u_breath = glGetUniformLocation(p, "breath");
    return s;
}

/* Lower-resolution rendering: a texture the shader draws into, then a
   stretch onto the surface. One per context is enough (sizes are rebuilt). */
static GLuint low_fbo, low_tex, blit_prog;
static int low_w, low_h;

static void ensure_low(int w, int h)
{
    if (low_fbo && low_w == w && low_h == h) return;
    if (!low_fbo) { glGenFramebuffers(1, &low_fbo); glGenTextures(1, &low_tex); }
    glBindTexture(GL_TEXTURE_2D, low_tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindFramebuffer(GL_FRAMEBUFFER, low_fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, low_tex, 0);
    low_w = w;
    low_h = h;
    if (!blit_prog) {
        static const char *fs =
            PRECISION
            "varying vec2 uv;\n"
            "uniform sampler2D tex;\n"
            "void main() { gl_FragColor = texture2D(tex, uv); }\n";
        blit_prog = link_program(&fs, 1);
    }
}

int pick_scale(int w, int h, int res, const Builtin *b)
{
    if (res == 1) return 1;
    if (res >= 2) return res;
    /* Auto: as sharp as the screen, since a stretched picture looks blurry. The built-in ones are
       light enough for any screen; a shader from elsewhere is only up to 2560x1600, because nothing
       here steps down one that is too heavy (Windows has its speed guard). */
    if (b) return 1;
    long px = (long)w * h, budget = 2560L * 1600L;
    int s = 1;
    while (px / ((long)s * s) > budget) s++;
    return s;
}

/* A pretend cursor, the same as the Windows version's preview.c: it drifts
   around the middle and clicks every 3 s, so frame series show the
   interactive wallpapers reacting. */
void fake_mouse(Frame *f, int w, int h, double at)
{
    double t = at - 8.4, age = fmod(fmod(t, 3.0) + 3.0, 3.0), c = t - age;
    f->mouse[0] = w * 0.5f + w * 0.25f * (float)sin(2 * M_PI * t / 6.0);
    f->mouse[1] = h * 0.5f + h * 0.15f * (float)sin(2 * M_PI * t / 3.0);
    f->click[0] = w * 0.5f + w * 0.25f * (float)sin(2 * M_PI * c / 6.0);
    f->click[1] = h * 0.5f + h * 0.15f * (float)sin(2 * M_PI * c / 3.0);
    f->click_age = (float)age;
    f->mouse_on = 1.0f;
}

void shader_draw(Shader *s, int w, int h, const Frame *f, int scale)
{
    GLint target = 0;
    int rw = w, rh = h;
    if (!s) {
        glClearColor(0, 0, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        return;
    }
    if (scale > 1) {
        glGetIntegerv(GL_FRAMEBUFFER_BINDING, &target);
        rw = (w + scale - 1) / scale;
        rh = (h + scale - 1) / scale;
        ensure_low(rw, rh);
        glBindFramebuffer(GL_FRAMEBUFFER, low_fbo);
    }
    glViewport(0, 0, rw, rh);
    glDisable(GL_BLEND);
    glUseProgram(s->prog);
    float k = (float)rw / (float)w;
    glUniform2f(s->u_res, (float)rw, (float)rh);
    glUniform1f(s->u_phase, f->phase);
    glUniform1f(s->u_time, (float)fmod(f->time, 86400.0)); /* keeps a float exact enough */
    glUniform2f(s->u_mouse, f->mouse[0] * k, f->mouse[1] * k);
    glUniform2f(s->u_click, f->click[0] * k, f->click[1] * k);
    glUniform1f(s->u_click_age, f->click_age);
    glUniform1f(s->u_mouse_on, f->mouse_on);
    glUniform1f(s->u_breath, f->breath);
    quad();
    if (scale > 1) {
        glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)target);
        glViewport(0, 0, w, h);
        glUseProgram(blit_prog);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, low_tex);
        glUniform1i(glGetUniformLocation(blit_prog, "tex"), 0);
        quad();
    }
}

void shader_free(Shader *s)
{
    if (!s) return;
    glDeleteProgram(s->prog);
    free(s);
}

void fit_scale(int tw, int th, int w, int h, Fit fit, float *sx, float *sy)
{
    float a = (float)w / (float)h, t = (float)tw / (float)th;
    *sx = *sy = 1.0f;
    if (fit == FIT_COVER) { if (a > t) *sy = t / a; else *sx = a / t; }
    else if (fit == FIT_CONTAIN) { if (a > t) *sx = a / t; else *sy = t / a; }
}

/* A texture over the whole area, fitted as the user chose: cover (filled,
   cropped), contain (whole, with black bars) or stretch. The texture's rows
   run bottom to top (OpenGL's order); flip_y draws it the other way up. */
void tex_draw(unsigned tex, int tw, int th, int w, int h, Fit fit, bool flip_y)
{
    static GLuint prog;
    static GLint u_scale, u_flip;
    if (!prog) {
        static const char *fs =
            PRECISION
            "varying vec2 uv;\n"
            "uniform sampler2D t;\n"
            "uniform vec2 scale;\n"
            "uniform float flip;\n"
            "void main() {\n"
            "    vec2 q = (uv - 0.5) * scale + 0.5;\n"
            "    q.y = mix(q.y, 1.0 - q.y, flip);\n"
            "    bool inside = q.x >= 0.0 && q.x <= 1.0 && q.y >= 0.0 && q.y <= 1.0;\n"
            "    gl_FragColor = inside ? vec4(texture2D(t, q).rgb, 1.0) : vec4(0.0, 0.0, 0.0, 1.0);\n"
            "}\n";
        prog = link_program(&fs, 1);
        u_scale = glGetUniformLocation(prog, "scale");
        u_flip = glGetUniformLocation(prog, "flip");
    }
    float sx, sy;
    fit_scale(tw, th, w, h, fit, &sx, &sy);
    glUseProgram(prog);
    glUniform2f(u_scale, sx, sy);
    glUniform1f(u_flip, flip_y ? 1.0f : 0.0f);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, tex);
    quad();
}

void dim_draw(float brightness)
{
    static GLuint prog;
    static GLint u_a;
    if (brightness >= 0.999f) return;
    if (!prog) {
        static const char *fs =
            "precision mediump float;\n"
            "uniform float a;\n"
            "void main() { gl_FragColor = vec4(0.0, 0.0, 0.0, a); }\n";
        prog = link_program(&fs, 1);
        u_a = glGetUniformLocation(prog, "a");
    }
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glUseProgram(prog);
    glUniform1f(u_a, 1.0f - brightness);
    quad();
    glDisable(GL_BLEND);
}

/* ---- the fade between two wallpapers ------------------------------------- */

/* One texture per surface, made at a change and deleted when the fade ends:
   nothing is kept while a wallpaper plays. The old frame is drawn straight
   into it, not copied from the surface: a copy needs the surface's colour
   format to match (Mesa's 10-bit surfaces don't), drawing works with any. */
static GLuint fade_tex[FADE_MAX], fade_fbo;

int fade_target(int i, int w, int h)
{
    if (i < 0 || i >= FADE_MAX) return -1;
    if (!fade_fbo) glGenFramebuffers(1, &fade_fbo);
    if (!fade_tex[i]) glGenTextures(1, &fade_tex[i]);
    glBindTexture(GL_TEXTURE_2D, fade_tex[i]);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindFramebuffer(GL_FRAMEBUFFER, fade_fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, fade_tex[i], 0);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glDeleteTextures(1, &fade_tex[i]);
        fade_tex[i] = 0;
        return -1;
    }
    return (int)fade_fbo;
}

/* Over the whole surface, whatever size it was drawn at; its brightness was
   applied when it was drawn. */
void fade_draw(int i, float opacity)
{
    static GLuint prog;
    static GLint u_a;
    if (i < 0 || i >= FADE_MAX || !fade_tex[i] || opacity <= 0.0f) return;
    if (!prog) {
        static const char *fs =
            PRECISION
            "varying vec2 uv;\n"
            "uniform sampler2D t;\n"
            "uniform float a;\n"
            "void main() { gl_FragColor = vec4(texture2D(t, uv).rgb, a); }\n";
        prog = link_program(&fs, 1);
        u_a = glGetUniformLocation(prog, "a");
    }
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glUseProgram(prog);
    glUniform1f(u_a, opacity > 1.0f ? 1.0f : opacity);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, fade_tex[i]);
    quad();
    glDisable(GL_BLEND);
}

/* A frame that came late moves the fade on by FADE_STEP_S at most, so a busy
   moment can't turn it into a cut. */
#define FADE_S 0.5
#define FADE_STEP_S 0.1
static struct { bool on, began; double saved, last, done; } fade;

void fade_keep(double now)
{
    fade.on = true;
    fade.began = false;
    fade.saved = now;
}

bool fade_on(void) { return fade.on; }
bool fade_late(double now) { return fade.on && !fade.began && now - fade.saved > FADE_WAIT_S; }

float fade_opacity(double now)
{
    if (!fade.on) return 0.0f;
    if (!fade.began) {
        fade.began = true;
        fade.done = 0;
    } else {
        fade.done += fmin(fmax(now - fade.last, 0.0), FADE_STEP_S);
    }
    fade.last = now;
    double x = fade.done / FADE_S;
    if (x >= 1.0) {
        fade_stop();
        return 0.0f;
    }
    return (float)(1.0 - x * x * (3.0 - 2.0 * x)); /* smoothstep: eases in and out */
}

void fade_stop(void)
{
    fade.on = false;
    for (int i = 0; i < FADE_MAX; i++)
        if (fade_tex[i]) {
            glDeleteTextures(1, &fade_tex[i]);
            fade_tex[i] = 0;
        }
    if (fade_fbo) {
        glDeleteFramebuffers(1, &fade_fbo);
        fade_fbo = 0;
    }
}
