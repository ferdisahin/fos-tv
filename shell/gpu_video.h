#ifndef FOS_GPU_VIDEO_H
#define FOS_GPU_VIDEO_H

/*
 * Pictures of the hardware decoder go to the graphics chip where they are in memory, without a copy.
 * The decoder writes its own layout (columns of 128 bytes, 8 or 10 bits), which only the graphics chip
 * reads quickly: the processor manages about 20 pictures per second at 1080 lines and 2 at 4K.
 */

#include <SDL.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#ifdef FOS_HAVE_GSTREAMER
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>
#include <gst/gst.h>
#include <gst/allocators/gstdmabuf.h>
#include <gst/video/video.h>
#include <gst/video/video-info-dma.h>

typedef struct {
    bool ready;
    SDL_Window *window;
    SDL_GLContext context;
    int output_width;
    int output_height;
    bool swapped; /* SDL keeps red and blue the other way round. */
    GLuint framebuffer;
    GLuint picture;
    GLuint programs[5]; /* Films: normal, HDR10 (PQ) and HLG. Interface: normal and HDR10. */
    GLuint layer;
    EGLDisplay (*eglGetCurrentDisplay)(void);
    const char *(*eglQueryString)(EGLDisplay, EGLint);
    PFNEGLCREATEIMAGEKHRPROC create;
    PFNEGLDESTROYIMAGEKHRPROC destroy;
    PFNGLEGLIMAGETARGETTEXTURE2DOESPROC target;
#define GPU_FUNCTIONS(X) \
    X(void, glAttachShader, (GLuint, GLuint)) X(void, glBindAttribLocation, (GLuint, GLuint, const GLchar *)) \
    X(void, glBindFramebuffer, (GLenum, GLuint)) X(void, glBindTexture, (GLenum, GLuint)) \
    X(GLenum, glCheckFramebufferStatus, (GLenum)) X(void, glCompileShader, (GLuint)) X(GLuint, glCreateProgram, (void)) \
    X(GLuint, glCreateShader, (GLenum)) X(void, glDrawArrays, (GLenum, GLint, GLsizei)) \
    X(void, glEnableVertexAttribArray, (GLuint)) X(void, glFlush, (void)) X(void, glFinish, (void)) \
    X(void, glFramebufferTexture2D, (GLenum, GLenum, GLenum, GLuint, GLint)) X(void, glGenFramebuffers, (GLsizei, GLuint *)) \
    X(void, glGenTextures, (GLsizei, GLuint *)) X(GLenum, glGetError, (void)) X(void, glGetIntegerv, (GLenum, GLint *)) \
    X(void, glGetProgramiv, (GLuint, GLenum, GLint *)) X(void, glGetShaderInfoLog, (GLuint, GLsizei, GLsizei *, GLchar *)) \
    X(void, glLinkProgram, (GLuint)) X(void, glReadPixels, (GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void *)) \
    X(void, glShaderSource, (GLuint, GLsizei, const GLchar *const *, const GLint *)) \
    X(void, glTexParameteri, (GLenum, GLenum, GLint)) X(void, glUseProgram, (GLuint)) \
    X(void, glVertexAttribPointer, (GLuint, GLint, GLenum, GLboolean, GLsizei, const void *)) \
    X(void, glViewport, (GLint, GLint, GLsizei, GLsizei))
#define X(result, name, arguments) result (*name) arguments;
    GPU_FUNCTIONS(X)
#undef X
} GpuVideo;

static GpuVideo gpu_video;

static GLuint gpu_program(GpuVideo *gpu, int kind) {
    static const char *vertex =
        "attribute vec2 at; varying vec2 uv;"
        "void main() { uv = at * 0.5 + 0.5; gl_Position = vec4(at, 0.0, 1.0); }";
    /* Light above the white of the interface is bent instead of cut, then turned into the colours of a normal TV. */
    static const char *bright =
        "vec3 show(vec3 light) {"
        " float m = max(light.r, max(light.g, light.b));"
        " if (m > 0.6) light *= (0.6 + 0.4 * (1.0 - exp((0.6 - m) / 0.9))) / m;"
        " light = mat3(1.6605, -0.1246, -0.0182, -0.5876, 1.1329, -0.1006, -0.0728, -0.0083, 1.1187) * light;"
        " return pow(clamp(light, 0.0, 1.0), vec3(1.0 / 2.2)); }";
    static const char *ends[] = {
        "void main() { gl_FragColor = vec4(seen(), 1.0).ORDER; }",
        "void main() { vec3 e = pow(clamp(seen(), 0.0, 1.0), vec3(1.0 / 78.84375));"
        " gl_FragColor = vec4(show(pow(max(e - 0.8359375, 0.0) / (18.8515625 - 18.6875 * e), vec3(1.0 / 0.1593017578)) * 49.26), 1.0).ORDER; }",
        "void main() { vec3 e = clamp(seen(), 0.0, 1.0);"
        " vec3 light = mix(e * e / 3.0, (exp((e - 0.55991073) / 0.17883277) + 0.28466892) / 12.0, step(0.5, e));"
        " float y = dot(light, vec3(0.2627, 0.678, 0.0593));"
        " gl_FragColor = vec4(show(light * pow(max(y, 0.0001), 0.2) * 4.926), 1.0).ORDER; }",
    };
    static const char *plain =
        "#extension GL_OES_EGL_image_external : require\nprecision highp float; varying vec2 uv; uniform samplerExternalOES picture;"
        "vec3 seen() { return texture2D(picture, uv).rgb; }";
    /* The interface above a film. On a TV in HDR mode its white has the usual 203 nits. */
    static const char *layer = "precision highp float; varying vec2 uv; uniform sampler2D picture;";
    static const char *flat = "void main() { gl_FragColor = texture2D(picture, uv).ORDER; }";
    static const char *raised =
        "void main() { vec4 c = texture2D(picture, uv).ORDER; vec3 light = pow(clamp(c.rgb / max(c.a, 0.001), 0.0, 1.0), vec3(2.2));"
        " light = mat3(0.6274, 0.0691, 0.0164, 0.3293, 0.9195, 0.088, 0.0433, 0.0114, 0.8956) * light * 0.0203;"
        " light = pow(light, vec3(0.1593017578)); light = pow((0.8359375 + 18.8515625 * light) / (1.0 + 18.6875 * light), vec3(78.84375));"
        " gl_FragColor = vec4(light * c.a, c.a); }";
    const char *source[] = {gpu->swapped ? "#define ORDER bgra\n" : "#define ORDER rgba\n", kind > 2 ? layer : plain, kind == 1 || kind == 2 ? bright : "", kind == 3 ? flat : kind == 4 ? raised : ends[kind]};
    GLuint program = gpu->glCreateProgram(), shaders[] = {gpu->glCreateShader(GL_VERTEX_SHADER), gpu->glCreateShader(GL_FRAGMENT_SHADER)};
    gpu->glShaderSource(shaders[0], 1, &vertex, NULL);
    gpu->glShaderSource(shaders[1], 4, source, NULL);
    for (int i = 0; i < 2; ++i) {
        gpu->glCompileShader(shaders[i]);
        gpu->glAttachShader(program, shaders[i]);
    }
    gpu->glBindAttribLocation(program, 0, "at");
    gpu->glLinkProgram(program);
    GLint linked = 0;
    gpu->glGetProgramiv(program, GL_LINK_STATUS, &linked);
    if (linked) return program;
    char text[300] = "";
    gpu->glGetShaderInfoLog(shaders[1], sizeof(text), NULL, text);
    fprintf(stderr, "FOS_GPU_VIDEO_FAILED program=%d %s\n", kind, text);
    return 0;
}

/* The format that SDL reports for a texture is not always the one it uses, so look at a red one. */
static bool gpu_swapped(GpuVideo *gpu, SDL_Renderer *renderer, SDL_GLContext before) {
    SDL_Texture *texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_TARGET, 4, 4);
    unsigned char pixel[4] = {0};
    GLint name = 0;
    SDL_GL_MakeCurrent(gpu->window, before);
    if (texture && SDL_SetRenderTarget(renderer, texture) == 0) {
        SDL_SetRenderDrawColor(renderer, 255, 0, 0, 255);
        SDL_RenderClear(renderer);
        SDL_SetRenderTarget(renderer, NULL);
        SDL_RenderFlush(renderer);
        if (SDL_GL_BindTexture(texture, NULL, NULL) == 0) {
            gpu->glGetIntegerv(GL_TEXTURE_BINDING_2D, &name);
            SDL_GL_UnbindTexture(texture);
        }
    }
    SDL_GL_MakeCurrent(gpu->window, gpu->context);
    if (name) {
        gpu->glBindFramebuffer(GL_FRAMEBUFFER, gpu->framebuffer);
        gpu->glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, (GLuint)name, 0);
        gpu->glReadPixels(1, 1, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
        gpu->glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
    }
    SDL_GL_MakeCurrent(gpu->window, before);
    if (texture) SDL_DestroyTexture(texture);
    SDL_GL_MakeCurrent(gpu->window, gpu->context);
    return pixel[2] > pixel[0];
}

/* Needs the OpenGL ES drawing of SDL. Everything is drawn in a context of its own, so SDL keeps its state. */
static bool gpu_video_open(SDL_Renderer *renderer) {
    GpuVideo *gpu = &gpu_video;
    SDL_RendererInfo info;
    const char *off = getenv("FOS_GPU_VIDEO");
    if ((off && strcmp(off, "0") == 0) || SDL_GetRendererInfo(renderer, &info) != 0 || strcmp(info.name, "opengles2") != 0) return false;
    SDL_RenderFlush(renderer);
    gpu->window = SDL_RenderGetWindow(renderer);
    SDL_GLContext before = SDL_GL_GetCurrentContext();
    if (!gpu->window || !before || !SDL_GL_ExtensionSupported("GL_OES_EGL_image_external")) return false;
    SDL_GetRendererOutputSize(renderer, &gpu->output_width, &gpu->output_height);
    bool complete = true;
#define X(result, name, arguments) complete = (*(void **)&gpu->name = SDL_GL_GetProcAddress(#name)) && complete;
    GPU_FUNCTIONS(X)
#undef X
    complete = (*(void **)&gpu->eglGetCurrentDisplay = SDL_GL_GetProcAddress("eglGetCurrentDisplay")) && complete;
    complete = (*(void **)&gpu->eglQueryString = SDL_GL_GetProcAddress("eglQueryString")) && complete;
    complete = (*(void **)&gpu->create = SDL_GL_GetProcAddress("eglCreateImageKHR")) && complete;
    complete = (*(void **)&gpu->destroy = SDL_GL_GetProcAddress("eglDestroyImageKHR")) && complete;
    complete = (*(void **)&gpu->target = SDL_GL_GetProcAddress("glEGLImageTargetTexture2DOES")) && complete;
    const char *extensions = complete ? gpu->eglQueryString(gpu->eglGetCurrentDisplay(), EGL_EXTENSIONS) : NULL;
    if (!extensions || !strstr(extensions, "EGL_EXT_image_dma_buf_import_modifiers")) return false;
    SDL_GL_SetAttribute(SDL_GL_SHARE_WITH_CURRENT_CONTEXT, 1);
    gpu->context = SDL_GL_CreateContext(gpu->window);
    SDL_GL_SetAttribute(SDL_GL_SHARE_WITH_CURRENT_CONTEXT, 0);
    if (gpu->context) {
        static const GLfloat corners[] = {-1, -1, 1, -1, -1, 1, 1, 1};
        gpu->ready = true;
        gpu->glGenFramebuffers(1, &gpu->framebuffer);
        gpu->swapped = gpu_swapped(gpu, renderer, before);
        for (int i = 0; i < 5; ++i) gpu->ready = (gpu->programs[i] = gpu_program(gpu, i)) && gpu->ready;
        gpu->glGenTextures(1, &gpu->picture);
        gpu->glGenTextures(1, &gpu->layer);
        gpu->glBindTexture(GL_TEXTURE_EXTERNAL_OES, gpu->picture);
        gpu->glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        gpu->glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        gpu->glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        gpu->glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        gpu->glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, corners);
        gpu->glEnableVertexAttribArray(0);
    }
    if (SDL_GL_MakeCurrent(gpu->window, before) != 0) gpu->ready = false;
    fprintf(stderr, "FOS_GPU_VIDEO ready=%s swapped=%s %s\n", gpu->ready ? "yes" : "no", gpu->swapped ? "yes" : "no", gpu->ready ? "" : SDL_GetError());
    return gpu->ready;
}

static void gpu_video_close(void) {
    if (gpu_video.context) SDL_GL_DeleteContext(gpu_video.context);
    memset(&gpu_video, 0, sizeof(gpu_video));
}

/* The size at which a picture is kept: never larger than the screen. */
static void gpu_video_size(int width, int height, int *w, int *h) {
    double scale = SDL_min(1.0, SDL_min((double)gpu_video.output_width / width, (double)gpu_video.output_height / height));
    *w = SDL_max(1, (int)(width * scale + 0.5));
    *h = SDL_max(1, (int)(height * scale + 0.5));
}

/* Columns of the decoder: GStreamer gives their number and height in rows of 8 lines, the driver wants the height in lines. */
static int gpu_pitch(const GstVideoInfoDmaDrm *drm, const GstVideoMeta *meta, guint plane) {
    int stride = meta->stride[plane];
    return drm->drm_modifier >> 56 == 7 ? (stride >> 16) * 8 / (plane ? 2 : 1) : stride;
}

static EGLImageKHR gpu_image(GpuVideo *gpu, EGLDisplay display, const GstVideoInfoDmaDrm *drm, GstBuffer *buffer, int transfer) {
    const GstVideoInfo *info = &drm->vinfo;
    const GstVideoMeta *meta = gst_buffer_get_video_meta(buffer);
    int width = GST_VIDEO_INFO_WIDTH(info), height = GST_VIDEO_INFO_HEIGHT(info);
    guint planes = meta ? meta->n_planes : 2;
    if (!meta) fprintf(stderr, "FOS_GPU_VIDEO_LAYOUT unknown\n");
    if (!meta || planes < 1 || planes > 3) return EGL_NO_IMAGE_KHR;
    EGLint list[64], n = 0;
#define PUT(name, value) (list[n++] = (EGLint)(name), list[n++] = (EGLint)(value))
    PUT(EGL_WIDTH, width);
    PUT(EGL_HEIGHT, height);
    PUT(EGL_LINUX_DRM_FOURCC_EXT, drm->drm_fourcc);
    GstVideoColorMatrix matrix = info->colorimetry.matrix;
    PUT(EGL_YUV_COLOR_SPACE_HINT_EXT, transfer || matrix == GST_VIDEO_COLOR_MATRIX_BT2020 ? EGL_ITU_REC2020_EXT :
        matrix == GST_VIDEO_COLOR_MATRIX_BT601 || (matrix != GST_VIDEO_COLOR_MATRIX_BT709 && height <= 576) ? EGL_ITU_REC601_EXT : EGL_ITU_REC709_EXT);
    PUT(EGL_SAMPLE_RANGE_HINT_EXT, info->colorimetry.range == GST_VIDEO_COLOR_RANGE_0_255 ? EGL_YUV_FULL_RANGE_EXT : EGL_YUV_NARROW_RANGE_EXT);
    static const EGLint names[3][5] = {
        {EGL_DMA_BUF_PLANE0_FD_EXT, EGL_DMA_BUF_PLANE0_OFFSET_EXT, EGL_DMA_BUF_PLANE0_PITCH_EXT, EGL_DMA_BUF_PLANE0_MODIFIER_LO_EXT, EGL_DMA_BUF_PLANE0_MODIFIER_HI_EXT},
        {EGL_DMA_BUF_PLANE1_FD_EXT, EGL_DMA_BUF_PLANE1_OFFSET_EXT, EGL_DMA_BUF_PLANE1_PITCH_EXT, EGL_DMA_BUF_PLANE1_MODIFIER_LO_EXT, EGL_DMA_BUF_PLANE1_MODIFIER_HI_EXT},
        {EGL_DMA_BUF_PLANE2_FD_EXT, EGL_DMA_BUF_PLANE2_OFFSET_EXT, EGL_DMA_BUF_PLANE2_PITCH_EXT, EGL_DMA_BUF_PLANE2_MODIFIER_LO_EXT, EGL_DMA_BUF_PLANE2_MODIFIER_HI_EXT},
    };
    for (guint i = 0; i < planes; ++i) {
        guint index, length;
        gsize skip;
        if (!gst_buffer_find_memory(buffer, meta->offset[i], 1, &index, &length, &skip)) return EGL_NO_IMAGE_KHR;
        GstMemory *memory = gst_buffer_peek_memory(buffer, index);
        if (!gst_is_dmabuf_memory(memory)) return EGL_NO_IMAGE_KHR;
        PUT(names[i][0], gst_dmabuf_memory_get_fd(memory));
        PUT(names[i][1], memory->offset + skip);
        PUT(names[i][2], gpu_pitch(drm, meta, i));
        PUT(names[i][3], drm->drm_modifier & 0xffffffffu);
        PUT(names[i][4], drm->drm_modifier >> 32);
    }
#undef PUT
    list[n] = EGL_NONE;
    return gpu->create(display, EGL_NO_CONTEXT, EGL_LINUX_DMA_BUF_EXT, NULL, list);
}

/* Draw a picture into a texture of SDL that is a render target: that of a sample, or `given`. */
static bool gpu_draw(SDL_Renderer *renderer, SDL_Texture *texture, const GstVideoInfoDmaDrm *drm, GstBuffer *buffer, EGLImageKHR given, int transfer) {
    GpuVideo *gpu = &gpu_video;
    int width, height;
    GLint name = 0;
    if (!gpu->ready || SDL_QueryTexture(texture, NULL, NULL, &width, &height) != 0) return false;
    SDL_RenderFlush(renderer);
    if (SDL_GL_BindTexture(texture, NULL, NULL) != 0) return false;
    gpu->glGetIntegerv(GL_TEXTURE_BINDING_2D, &name);
    SDL_GL_UnbindTexture(texture);
    SDL_GLContext before = SDL_GL_GetCurrentContext();
    if (!name || SDL_GL_MakeCurrent(gpu->window, gpu->context) != 0) return false;
    EGLDisplay display = gpu->eglGetCurrentDisplay();
    EGLImageKHR image = given ? given : gpu_image(gpu, display, drm, buffer, transfer);
    bool ok = image != EGL_NO_IMAGE_KHR;
    if (ok) {
        while (gpu->glGetError() != GL_NO_ERROR) {}
        gpu->glUseProgram(gpu->programs[transfer]);
        gpu->glBindTexture(GL_TEXTURE_EXTERNAL_OES, gpu->picture);
        gpu->target(GL_TEXTURE_EXTERNAL_OES, image);
        gpu->glBindFramebuffer(GL_FRAMEBUFFER, gpu->framebuffer);
        gpu->glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, (GLuint)name, 0);
        ok = gpu->glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        gpu->glViewport(0, 0, width, height);
        gpu->glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        gpu->glFlush();
        ok = gpu->glGetError() == GL_NO_ERROR && ok;
    }
    if (image != EGL_NO_IMAGE_KHR && !given) gpu->destroy(display, image);
    SDL_GL_MakeCurrent(gpu->window, before);
    return ok;
}

static bool gpu_video_draw(SDL_Renderer *renderer, SDL_Texture *texture, const GstVideoInfoDmaDrm *drm, GstBuffer *buffer, int transfer) {
    return gpu_draw(renderer, texture, drm, buffer, EGL_NO_IMAGE_KHR, transfer);
}

static bool gpu_image_draw(SDL_Renderer *renderer, SDL_Texture *texture, EGLImageKHR image) {
    return gpu_draw(renderer, texture, NULL, NULL, image, 0);
}

/* Pictures that another program has drawn, see app_screen.h. */
static uint32_t gpu_image_format(uint32_t format) {
    /* SDL trades red and blue when it reads such a texture, so name them the other way round. */
    static const uint32_t pairs[][2] = {{GST_MAKE_FOURCC('X', 'R', '2', '4'), GST_MAKE_FOURCC('X', 'B', '2', '4')}, {GST_MAKE_FOURCC('A', 'R', '2', '4'), GST_MAKE_FOURCC('A', 'B', '2', '4')}};
    for (int i = 0; i < 2 && gpu_video.swapped; ++i) for (int k = 0; k < 2; ++k) if (format == pairs[i][k]) return pairs[i][1 - k];
    return format;
}

/* `matrix` is 0 for pictures that have no colour space of films. */
static EGLImageKHR gpu_image_film(int width, int height, uint32_t format, uint64_t modifier, int planes, const int *files, const uint32_t *offsets, const uint32_t *strides, int matrix, bool full) {
    static const EGLint names[4][5] = {
        {EGL_DMA_BUF_PLANE0_FD_EXT, EGL_DMA_BUF_PLANE0_OFFSET_EXT, EGL_DMA_BUF_PLANE0_PITCH_EXT, EGL_DMA_BUF_PLANE0_MODIFIER_LO_EXT, EGL_DMA_BUF_PLANE0_MODIFIER_HI_EXT},
        {EGL_DMA_BUF_PLANE1_FD_EXT, EGL_DMA_BUF_PLANE1_OFFSET_EXT, EGL_DMA_BUF_PLANE1_PITCH_EXT, EGL_DMA_BUF_PLANE1_MODIFIER_LO_EXT, EGL_DMA_BUF_PLANE1_MODIFIER_HI_EXT},
        {EGL_DMA_BUF_PLANE2_FD_EXT, EGL_DMA_BUF_PLANE2_OFFSET_EXT, EGL_DMA_BUF_PLANE2_PITCH_EXT, EGL_DMA_BUF_PLANE2_MODIFIER_LO_EXT, EGL_DMA_BUF_PLANE2_MODIFIER_HI_EXT},
        {EGL_DMA_BUF_PLANE3_FD_EXT, EGL_DMA_BUF_PLANE3_OFFSET_EXT, EGL_DMA_BUF_PLANE3_PITCH_EXT, EGL_DMA_BUF_PLANE3_MODIFIER_LO_EXT, EGL_DMA_BUF_PLANE3_MODIFIER_HI_EXT},
    };
    GpuVideo *gpu = &gpu_video;
    EGLint list[56] = {EGL_WIDTH, width, EGL_HEIGHT, height, EGL_LINUX_DRM_FOURCC_EXT, (EGLint)gpu_image_format(format)}, n = 6;
    if (!gpu->ready) return NULL;
    if (matrix) {
        list[n++] = EGL_YUV_COLOR_SPACE_HINT_EXT;
        list[n++] = matrix == 601 ? EGL_ITU_REC601_EXT : EGL_ITU_REC709_EXT;
        list[n++] = EGL_SAMPLE_RANGE_HINT_EXT;
        list[n++] = full ? EGL_YUV_FULL_RANGE_EXT : EGL_YUV_NARROW_RANGE_EXT;
    }
    for (int i = 0; i < planes; ++i) {
        const EGLint values[5] = {files[i], (EGLint)offsets[i], (EGLint)strides[i], (EGLint)(modifier & 0xffffffffu), (EGLint)(modifier >> 32)};
        for (int k = 0; k < (modifier == 0x00ffffffffffffffull ? 3 : 5); ++k) {
            list[n++] = names[i][k];
            list[n++] = values[k];
        }
    }
    list[n] = EGL_NONE;
    return gpu->create(gpu->eglGetCurrentDisplay(), EGL_NO_CONTEXT, EGL_LINUX_DMA_BUF_EXT, NULL, list);
}

static EGLImageKHR gpu_image_planes(int width, int height, uint32_t format, uint64_t modifier, int planes, const int *files, const uint32_t *offsets, const uint32_t *strides) {
    return gpu_image_film(width, height, format, modifier, planes, files, offsets, strides, 0, false);
}

/* Whether brightness and colours are apart, as in films. */
static bool gpu_image_mixed(uint32_t format) {
    return format == GST_MAKE_FOURCC('N', 'V', '1', '2') || format == GST_MAKE_FOURCC('Y', 'U', '1', '2');
}

static void gpu_image_free(EGLImageKHR image) {
    if (gpu_video.ready) gpu_video.destroy(gpu_video.eglGetCurrentDisplay(), image);
}

/* A texture of SDL that is the picture itself, not a copy of it. A copy of every picture would keep the graphics processor busy. */
static SDL_Texture *gpu_image_texture(SDL_Renderer *renderer, int width, int height, EGLImageKHR image) {
    GpuVideo *gpu = &gpu_video;
    SDL_Texture *texture = gpu->ready ? SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, width, height) : NULL;
    if (!texture) return NULL;
    SDL_RenderFlush(renderer);
    bool ok = SDL_GL_BindTexture(texture, NULL, NULL) == 0;
    if (ok) {
        while (gpu->glGetError() != GL_NO_ERROR) {}
        gpu->target(GL_TEXTURE_2D, image);
        ok = gpu->glGetError() == GL_NO_ERROR;
        SDL_GL_UnbindTexture(texture);
    }
    if (ok) return texture;
    SDL_DestroyTexture(texture);
    return NULL;
}

/* Hand over what was drawn so far. The kernel then keeps others from changing its pictures until they are read. */
static void gpu_flush(SDL_Renderer *renderer) {
    SDL_RenderFlush(renderer);
    if (gpu_video.ready) gpu_video.glFlush();
}

/* Copy the interface, drawn into a texture of SDL, to a buffer that the display shows above the film. */
static bool gpu_layer_draw(SDL_Renderer *renderer, SDL_Texture *texture, int fd, int width, int height, int pitch, bool hdr) {
    GpuVideo *gpu = &gpu_video;
    GLint name = 0;
    SDL_RenderFlush(renderer);
    if (!gpu->context || SDL_GL_BindTexture(texture, NULL, NULL) != 0) return false;
    gpu->glGetIntegerv(GL_TEXTURE_BINDING_2D, &name);
    SDL_GL_UnbindTexture(texture);
    SDL_GLContext before = SDL_GL_GetCurrentContext();
    if (!name || SDL_GL_MakeCurrent(gpu->window, gpu->context) != 0) return false;
    EGLDisplay display = gpu->eglGetCurrentDisplay();
    EGLint list[] = {EGL_WIDTH, width, EGL_HEIGHT, height, EGL_LINUX_DRM_FOURCC_EXT, GST_MAKE_FOURCC('A', 'B', '2', '4'), EGL_DMA_BUF_PLANE0_FD_EXT, fd,
                     EGL_DMA_BUF_PLANE0_OFFSET_EXT, 0, EGL_DMA_BUF_PLANE0_PITCH_EXT, pitch, EGL_NONE};
    EGLImageKHR image = gpu->create(display, EGL_NO_CONTEXT, EGL_LINUX_DMA_BUF_EXT, NULL, list);
    bool ok = image != EGL_NO_IMAGE_KHR;
    if (ok) {
        while (gpu->glGetError() != GL_NO_ERROR) {}
        gpu->glBindTexture(GL_TEXTURE_2D, gpu->layer);
        gpu->target(GL_TEXTURE_2D, image);
        gpu->glBindFramebuffer(GL_FRAMEBUFFER, gpu->framebuffer);
        gpu->glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, gpu->layer, 0);
        ok = gpu->glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        gpu->glViewport(0, 0, width, height);
        gpu->glUseProgram(gpu->programs[hdr ? 4 : 3]);
        gpu->glBindTexture(GL_TEXTURE_2D, (GLuint)name);
        gpu->glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        gpu->glFinish();
        ok = gpu->glGetError() == GL_NO_ERROR && ok;
        gpu->destroy(display, image);
    }
    SDL_GL_MakeCurrent(gpu->window, before);
    return ok;
}
#endif

#endif
