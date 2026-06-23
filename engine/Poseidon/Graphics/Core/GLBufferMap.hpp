#pragma once

#include <glad/gl.h>

#ifdef __EMSCRIPTEN__
#include <cstdlib>
#include <unordered_map>
#endif

// Buffer-mapping helpers with the usage hint baked into the API name.
//
// `glMapBufferRange` takes a runtime `GLbitfield` of access flags, of which
// `GL_MAP_INVALIDATE_BUFFER_BIT` is one.  Passing INVALIDATE on a
// `GL_STATIC_DRAW` buffer contradicts the static promise; NVIDIA reacts by
// demoting the buffer to host memory (KHR_debug perf warning 131186, frame-time
// regression).
//
// The wrong combination is made unrepresentable: there is no
// public API in this header that maps a static buffer with INVALIDATE,
// or maps a dynamic buffer without it.  Callers pick one of two named
// functions based on the buffer's actual usage hint, and the GL flag
// bundle each one passes is locked at the callsite.
//
// `MapDynamicWriteInvalidate` — for buffers created with
//   `GL_DYNAMIC_DRAW`.  Bakes in `GL_MAP_WRITE_BIT |
//   GL_MAP_INVALIDATE_BUFFER_BIT`.  The INVALIDATE flag is what makes
//   the dynamic path stall-free (driver hands back fresh storage
//   while the GPU finishes with the old contents).
//
// `MapStaticWriteOnce` — for buffers created with `GL_STATIC_DRAW`.
//   Uses plain `glMapBuffer(... GL_WRITE_ONLY)`.  No INVALIDATE flag;
//   the driver-side optimisation that flag enables doesn't apply to
//   a buffer the driver placed in VRAM and intends to leave there.
//
// There is intentionally *no* third helper.  Any combination of "STATIC buffer
// + INVALIDATE flag" or "DYNAMIC buffer + no INVALIDATE" is the bug class this
// header prevents; making it representable re-opens the regression path.

namespace Poseidon
{
namespace render::buf
{

#ifdef __EMSCRIPTEN__
// WebGL2 has NO buffer-mapping API at all — glMapBuffer / glMapBufferRange /
// glUnmapBuffer don't exist (glad leaves them null → "null function"). Emulate
// the map/fill/unmap pattern with a CPU staging copy: Map* mallocs a host buffer
// and remembers it per target; Unmap() flushes it to the GL buffer with
// glBufferSubData and frees it. Map/unmap here are paired and single-threaded
// (asset upload), and only one mapping per target is live at a time, so a small
// target-keyed table is sufficient. The buffer the caller bound to `target`
// before mapping is still bound at Unmap, so glBufferSubData hits the right one.
namespace detail
{
struct WebBufferMap
{
    void* ptr;
    GLintptr offset;
    GLsizeiptr length;
};
inline std::unordered_map<GLenum, WebBufferMap>& WebBufferMaps()
{
    static std::unordered_map<GLenum, WebBufferMap> maps;
    return maps;
}
} // namespace detail
#endif

inline void* MapDynamicWriteInvalidate(GLenum target, GLintptr offset, GLsizeiptr length)
{
#ifdef __EMSCRIPTEN__
    void* ptr = std::malloc(length > 0 ? static_cast<size_t>(length) : 1);
    detail::WebBufferMaps()[target] = detail::WebBufferMap{ptr, offset, length};
    return ptr;
#else
    constexpr GLbitfield kFlags = GL_MAP_WRITE_BIT | GL_MAP_INVALIDATE_BUFFER_BIT;
    return glMapBufferRange(target, offset, length, kFlags);
#endif
}

inline void* MapStaticWriteOnce(GLenum target)
{
#ifdef __EMSCRIPTEN__
    // glMapBuffer maps the whole buffer; recover its size from GL since the
    // caller doesn't pass one.
    GLint size = 0;
    glGetBufferParameteriv(target, GL_BUFFER_SIZE, &size);
    void* ptr = std::malloc(size > 0 ? static_cast<size_t>(size) : 1);
    detail::WebBufferMaps()[target] = detail::WebBufferMap{ptr, 0, size};
    return ptr;
#else
    return glMapBuffer(target, GL_WRITE_ONLY);
#endif
}

// Finish a mapped write opened by one of the Map* helpers above. On desktop this
// is glUnmapBuffer; on WebGL2 it flushes the CPU staging copy to the bound buffer
// via glBufferSubData and frees it. Always use this instead of glUnmapBuffer so
// the web path stays correct.
inline GLboolean Unmap(GLenum target)
{
#ifdef __EMSCRIPTEN__
    auto& maps = detail::WebBufferMaps();
    auto it = maps.find(target);
    if (it == maps.end())
        return GL_FALSE;
    glBufferSubData(target, it->second.offset, it->second.length, it->second.ptr);
    std::free(it->second.ptr);
    maps.erase(it);
    return GL_TRUE;
#else
    return glUnmapBuffer(target);
#endif
}

} // namespace render::buf

} // namespace Poseidon
