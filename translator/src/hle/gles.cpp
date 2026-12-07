// OpenGL ES 2.0: the game's GL calls go straight to the host driver.
//
// Most functions only need their arguments converted (wrap<>). The exceptions are pointers that are not
// pointers: glVertexAttribPointer and glDrawElements take a byte offset when a buffer object is bound,
// so the bound buffers are tracked per EGL context. glShaderSource takes an array of guest string
// pointers, and glGetString returns host memory, which is copied into the guest once.
#include <EGL/egl.h>
#include <GLES2/gl2.h>

#include <cstdint>
#include <map>
#include <mutex>
#include <vector>

#include "../imports.h"

namespace phx {
namespace {

// Buffer bindings of the context current on this thread.
struct Bindings {
    EGLContext context = EGL_NO_CONTEXT;
    GLuint array = 0;
    GLuint element = 0;
};
thread_local Bindings t_bound;

Bindings& bound() {
    EGLContext now = eglGetCurrentContext();
    if (now != t_bound.context) t_bound = Bindings{now, 0, 0};  // a new context starts with nothing bound
    return t_bound;
}

const void* data_pointer(GLuint buffer, gaddr p) {
    if (buffer) return reinterpret_cast<const void*>(static_cast<std::uintptr_t>(p));  // offset into the buffer
    return p ? g2h(p) : nullptr;
}

void h_bind_buffer(Call& c) {
    GLenum target = c.u32();
    GLuint buffer = c.u32();
    if (target == GL_ARRAY_BUFFER) bound().array = buffer;
    else if (target == GL_ELEMENT_ARRAY_BUFFER) bound().element = buffer;
    glBindBuffer(target, buffer);
}

void h_delete_buffers(Call& c) {
    GLsizei n = c.i32();
    const GLuint* ids = c.p<const GLuint>();
    Bindings& b = bound();
    for (GLsizei i = 0; ids && i < n; i++) {  // deleting a bound buffer unbinds it
        if (ids[i] == b.array) b.array = 0;
        if (ids[i] == b.element) b.element = 0;
    }
    glDeleteBuffers(n, ids);
}

void h_vertex_attrib_pointer(Call& c) {
    GLuint index = c.u32();
    GLint size = c.i32();
    GLenum type = c.u32();
    GLboolean normalized = static_cast<GLboolean>(c.u32());
    GLsizei stride = c.i32();
    gaddr p = c.u32();
    glVertexAttribPointer(index, size, type, normalized, stride, data_pointer(bound().array, p));
}

void h_draw_elements(Call& c) {
    GLenum mode = c.u32();
    GLsizei count = c.i32();
    GLenum type = c.u32();
    gaddr p = c.u32();
    glDrawElements(mode, count, type, data_pointer(bound().element, p));
}

void h_shader_source(Call& c) {
    GLuint shader = c.u32();
    GLsizei count = c.i32();
    gaddr strings = c.u32();
    const GLint* lengths = c.p<const GLint>();
    std::vector<const GLchar*> host(count > 0 ? count : 0);
    for (GLsizei i = 0; i < count; i++) host[i] = gstr(r32(strings + 4 * i));
    glShaderSource(shader, count, host.data(), lengths);
}

void h_get_string(Call& c) {
    static std::mutex mu;
    static std::map<GLenum, gaddr> copies;
    GLenum name = c.u32();
    std::lock_guard<std::mutex> lock(mu);
    auto it = copies.find(name);
    if (it == copies.end()) {
        auto s = reinterpret_cast<const char*>(glGetString(name));
        if (!s) {
            c.ret(0);
            return;
        }
        it = copies.emplace(name, gstrdup(s)).first;
    }
    c.ret(it->second);
}

#define W(F) {#F, wrap<&F>}

Registrar reg({
    {"glBindBuffer", h_bind_buffer}, {"glDeleteBuffers", h_delete_buffers},
    {"glVertexAttribPointer", h_vertex_attrib_pointer}, {"glDrawElements", h_draw_elements},
    {"glShaderSource", h_shader_source}, {"glGetString", h_get_string},
    W(glActiveTexture), W(glAttachShader), W(glBindAttribLocation), W(glBindFramebuffer),
    W(glBindRenderbuffer), W(glBindTexture), W(glBlendEquation), W(glBlendFunc), W(glBufferData),
    W(glBufferSubData), W(glCheckFramebufferStatus), W(glClear), W(glClearColor), W(glClearDepthf),
    W(glClearStencil), W(glCompileShader), W(glCompressedTexImage2D), W(glCreateProgram), W(glCreateShader),
    W(glDeleteFramebuffers), W(glDeleteProgram), W(glDeleteRenderbuffers), W(glDeleteShader),
    W(glDeleteTextures), W(glDepthFunc), W(glDepthMask), W(glDisable), W(glDisableVertexAttribArray),
    W(glDrawArrays), W(glEnable), W(glEnableVertexAttribArray), W(glFramebufferRenderbuffer),
    W(glFramebufferTexture2D), W(glGenBuffers), W(glGenFramebuffers), W(glGenRenderbuffers), W(glGenTextures),
    W(glGenerateMipmap), W(glGetBooleanv), W(glGetError), W(glGetFloatv), W(glGetIntegerv),
    W(glGetProgramInfoLog), W(glGetProgramiv), W(glGetShaderInfoLog), W(glGetShaderSource), W(glGetShaderiv),
    W(glGetUniformLocation), W(glIsEnabled), W(glLineWidth), W(glLinkProgram), W(glPixelStorei),
    W(glReadPixels), W(glRenderbufferStorage), W(glScissor), W(glStencilFunc), W(glStencilMask),
    W(glStencilOp), W(glTexImage2D), W(glTexParameteri), W(glUniform1f), W(glUniform1i), W(glUniform2f),
    W(glUniform2fv), W(glUniform2i), W(glUniform2iv), W(glUniform3f), W(glUniform3fv), W(glUniform3i),
    W(glUniform3iv), W(glUniform4f), W(glUniform4fv), W(glUniform4i), W(glUniform4iv), W(glUniformMatrix4fv),
    W(glUseProgram), W(glViewport),
});

#undef W

}  // namespace
}  // namespace phx
