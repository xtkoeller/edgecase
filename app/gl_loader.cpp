#include "app/gl_loader.hpp"

#include <SDL3/SDL_video.h>

namespace edgecase::app {

namespace gl {

PFNGLGENVERTEXARRAYSPROC GenVertexArrays = nullptr;
PFNGLBINDVERTEXARRAYPROC BindVertexArray = nullptr;
PFNGLDELETEVERTEXARRAYSPROC DeleteVertexArrays = nullptr;

PFNGLGENBUFFERSPROC GenBuffers = nullptr;
PFNGLBINDBUFFERPROC BindBuffer = nullptr;
PFNGLBUFFERDATAPROC BufferData = nullptr;
PFNGLBUFFERSUBDATAPROC BufferSubData = nullptr;
PFNGLDELETEBUFFERSPROC DeleteBuffers = nullptr;

PFNGLCREATESHADERPROC CreateShader = nullptr;
PFNGLSHADERSOURCEPROC ShaderSource = nullptr;
PFNGLCOMPILESHADERPROC CompileShader = nullptr;
PFNGLGETSHADERIVPROC GetShaderiv = nullptr;
PFNGLGETSHADERINFOLOGPROC GetShaderInfoLog = nullptr;
PFNGLDELETESHADERPROC DeleteShader = nullptr;

PFNGLCREATEPROGRAMPROC CreateProgram = nullptr;
PFNGLATTACHSHADERPROC AttachShader = nullptr;
PFNGLLINKPROGRAMPROC LinkProgram = nullptr;
PFNGLGETPROGRAMIVPROC GetProgramiv = nullptr;
PFNGLGETPROGRAMINFOLOGPROC GetProgramInfoLog = nullptr;
PFNGLUSEPROGRAMPROC UseProgram = nullptr;
PFNGLDELETEPROGRAMPROC DeleteProgram = nullptr;

PFNGLGETUNIFORMLOCATIONPROC GetUniformLocation = nullptr;
PFNGLUNIFORMMATRIX4FVPROC UniformMatrix4fv = nullptr;
PFNGLUNIFORM4FPROC Uniform4f = nullptr;
PFNGLUNIFORM3FPROC Uniform3f = nullptr;
PFNGLUNIFORM2FPROC Uniform2f = nullptr;
PFNGLUNIFORM1FPROC Uniform1f = nullptr;
PFNGLUNIFORM1IPROC Uniform1i = nullptr;

PFNGLENABLEVERTEXATTRIBARRAYPROC EnableVertexAttribArray = nullptr;
PFNGLVERTEXATTRIBPOINTERPROC VertexAttribPointer = nullptr;

PFNGLGENFRAMEBUFFERSPROC GenFramebuffers = nullptr;
PFNGLBINDFRAMEBUFFERPROC BindFramebuffer = nullptr;
PFNGLDELETEFRAMEBUFFERSPROC DeleteFramebuffers = nullptr;
PFNGLFRAMEBUFFERTEXTURE2DPROC FramebufferTexture2D = nullptr;
PFNGLCHECKFRAMEBUFFERSTATUSPROC CheckFramebufferStatus = nullptr;
PFNGLDRAWBUFFERSPROC DrawBuffers = nullptr;
PFNGLBLITFRAMEBUFFERPROC BlitFramebuffer = nullptr;

PFNGLGENRENDERBUFFERSPROC GenRenderbuffers = nullptr;
PFNGLBINDRENDERBUFFERPROC BindRenderbuffer = nullptr;
PFNGLDELETERENDERBUFFERSPROC DeleteRenderbuffers = nullptr;
PFNGLRENDERBUFFERSTORAGEPROC RenderbufferStorage = nullptr;
PFNGLRENDERBUFFERSTORAGEMULTISAMPLEPROC RenderbufferStorageMultisample = nullptr;
PFNGLFRAMEBUFFERRENDERBUFFERPROC FramebufferRenderbuffer = nullptr;

PFNGLACTIVETEXTUREPROC ActiveTexture = nullptr;

}  // namespace gl

namespace {

template <typename FnPtr>
bool load_proc(FnPtr& dst, const char* name) noexcept {
    dst = reinterpret_cast<FnPtr>(SDL_GL_GetProcAddress(name));
    return dst != nullptr;
}

}  // namespace

bool load_gl_functions() noexcept {
    bool ok = true;
    ok = load_proc(gl::GenVertexArrays, "glGenVertexArrays") && ok;
    ok = load_proc(gl::BindVertexArray, "glBindVertexArray") && ok;
    ok = load_proc(gl::DeleteVertexArrays, "glDeleteVertexArrays") && ok;

    ok = load_proc(gl::GenBuffers, "glGenBuffers") && ok;
    ok = load_proc(gl::BindBuffer, "glBindBuffer") && ok;
    ok = load_proc(gl::BufferData, "glBufferData") && ok;
    ok = load_proc(gl::BufferSubData, "glBufferSubData") && ok;
    ok = load_proc(gl::DeleteBuffers, "glDeleteBuffers") && ok;

    ok = load_proc(gl::CreateShader, "glCreateShader") && ok;
    ok = load_proc(gl::ShaderSource, "glShaderSource") && ok;
    ok = load_proc(gl::CompileShader, "glCompileShader") && ok;
    ok = load_proc(gl::GetShaderiv, "glGetShaderiv") && ok;
    ok = load_proc(gl::GetShaderInfoLog, "glGetShaderInfoLog") && ok;
    ok = load_proc(gl::DeleteShader, "glDeleteShader") && ok;

    ok = load_proc(gl::CreateProgram, "glCreateProgram") && ok;
    ok = load_proc(gl::AttachShader, "glAttachShader") && ok;
    ok = load_proc(gl::LinkProgram, "glLinkProgram") && ok;
    ok = load_proc(gl::GetProgramiv, "glGetProgramiv") && ok;
    ok = load_proc(gl::GetProgramInfoLog, "glGetProgramInfoLog") && ok;
    ok = load_proc(gl::UseProgram, "glUseProgram") && ok;
    ok = load_proc(gl::DeleteProgram, "glDeleteProgram") && ok;

    ok = load_proc(gl::GetUniformLocation, "glGetUniformLocation") && ok;
    ok = load_proc(gl::UniformMatrix4fv, "glUniformMatrix4fv") && ok;
    ok = load_proc(gl::Uniform4f, "glUniform4f") && ok;
    ok = load_proc(gl::Uniform3f, "glUniform3f") && ok;
    ok = load_proc(gl::Uniform1f, "glUniform1f") && ok;

    ok = load_proc(gl::EnableVertexAttribArray, "glEnableVertexAttribArray") && ok;
    ok = load_proc(gl::VertexAttribPointer, "glVertexAttribPointer") && ok;

    // Optional GL 3.0/3.3 Core FBO/MRT/MSAA bloom extensions (graceful fallback if unavailable)
    (void)load_proc(gl::Uniform2f, "glUniform2f");
    (void)load_proc(gl::Uniform1i, "glUniform1i");
    (void)load_proc(gl::GenFramebuffers, "glGenFramebuffers");
    (void)load_proc(gl::BindFramebuffer, "glBindFramebuffer");
    (void)load_proc(gl::DeleteFramebuffers, "glDeleteFramebuffers");
    (void)load_proc(gl::FramebufferTexture2D, "glFramebufferTexture2D");
    (void)load_proc(gl::CheckFramebufferStatus, "glCheckFramebufferStatus");
    (void)load_proc(gl::DrawBuffers, "glDrawBuffers");
    (void)load_proc(gl::BlitFramebuffer, "glBlitFramebuffer");
    (void)load_proc(gl::GenRenderbuffers, "glGenRenderbuffers");
    (void)load_proc(gl::BindRenderbuffer, "glBindRenderbuffer");
    (void)load_proc(gl::DeleteRenderbuffers, "glDeleteRenderbuffers");
    (void)load_proc(gl::RenderbufferStorage, "glRenderbufferStorage");
    (void)load_proc(gl::RenderbufferStorageMultisample, "glRenderbufferStorageMultisample");
    (void)load_proc(gl::FramebufferRenderbuffer, "glFramebufferRenderbuffer");
    (void)load_proc(gl::ActiveTexture, "glActiveTexture");

    return ok;
}

bool gl_bloom_fbo_supported() noexcept {
    return gl::GenFramebuffers != nullptr &&
           gl::BindFramebuffer != nullptr &&
           gl::DeleteFramebuffers != nullptr &&
           gl::FramebufferTexture2D != nullptr &&
           gl::CheckFramebufferStatus != nullptr &&
           gl::DrawBuffers != nullptr &&
           gl::GenRenderbuffers != nullptr &&
           gl::BindRenderbuffer != nullptr &&
           gl::DeleteRenderbuffers != nullptr &&
           gl::RenderbufferStorage != nullptr &&
           gl::FramebufferRenderbuffer != nullptr &&
           gl::ActiveTexture != nullptr &&
           gl::Uniform1i != nullptr &&
           gl::Uniform2f != nullptr;
}

bool gl_msaa_blit_supported() noexcept {
    return gl_bloom_fbo_supported() &&
           gl::RenderbufferStorageMultisample != nullptr &&
           gl::BlitFramebuffer != nullptr;
}

}  // namespace edgecase::app
