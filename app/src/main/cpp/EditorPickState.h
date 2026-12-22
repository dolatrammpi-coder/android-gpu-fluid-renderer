#pragma once
#include <GLES3/gl32.h>
#include <array>

// Picking runs between preview frames on the owning GL thread. Restore the caller,
// including pack/PBO state, instead of relying on the next draw to repair it.
struct EditorPickState {
    GLint drawFbo,readFbo,viewport[4],scissor[4],program,vao,active,rbo,ssbo,packBuffer,unpackBuffer;
    GLint depthFunc,frontFace,cullMode,packAlign,packRow,packX,packY;
    GLboolean depthMask,colorMask[4];GLfloat clearColor[4],clearDepth;
    std::array<GLenum,10> caps{{GL_DEPTH_TEST,GL_BLEND,GL_CULL_FACE,GL_SCISSOR_TEST,GL_DITHER,GL_STENCIL_TEST,GL_POLYGON_OFFSET_FILL,GL_SAMPLE_ALPHA_TO_COVERAGE,GL_SAMPLE_COVERAGE,GL_RASTERIZER_DISCARD}};
    std::array<GLboolean,10> enabled{};std::array<GLint,16> textures{};std::array<GLint,4> buffers{};
    EditorPickState() {
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&drawFbo);glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&readFbo);
        glGetIntegerv(GL_VIEWPORT,viewport);glGetIntegerv(GL_SCISSOR_BOX,scissor);
        glGetIntegerv(GL_CURRENT_PROGRAM,&program);glGetIntegerv(GL_VERTEX_ARRAY_BINDING,&vao);glGetIntegerv(GL_ACTIVE_TEXTURE,&active);
        glGetIntegerv(GL_RENDERBUFFER_BINDING,&rbo);glGetIntegerv(GL_SHADER_STORAGE_BUFFER_BINDING,&ssbo);
        glGetIntegerv(GL_DEPTH_FUNC,&depthFunc);glGetIntegerv(GL_FRONT_FACE,&frontFace);glGetIntegerv(GL_CULL_FACE_MODE,&cullMode);
        glGetBooleanv(GL_DEPTH_WRITEMASK,&depthMask);glGetBooleanv(GL_COLOR_WRITEMASK,colorMask);
        glGetFloatv(GL_COLOR_CLEAR_VALUE,clearColor);glGetFloatv(GL_DEPTH_CLEAR_VALUE,&clearDepth);
        glGetIntegerv(GL_PACK_ALIGNMENT,&packAlign);glGetIntegerv(GL_PACK_ROW_LENGTH,&packRow);glGetIntegerv(GL_PACK_SKIP_PIXELS,&packX);glGetIntegerv(GL_PACK_SKIP_ROWS,&packY);
        glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING,&packBuffer);glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING,&unpackBuffer);
        for(std::size_t i=0;i<caps.size();++i)enabled[i]=glIsEnabled(caps[i]);
        for(int i=0;i<16;++i){glActiveTexture(GL_TEXTURE0+i);glGetIntegerv(GL_TEXTURE_BINDING_2D,&textures[i]);}
        for(int i=0;i<4;++i)glGetIntegeri_v(GL_SHADER_STORAGE_BUFFER_BINDING,4+i,&buffers[i]);
        glActiveTexture(GL_TEXTURE0);glBindBuffer(GL_PIXEL_PACK_BUFFER,0);glBindBuffer(GL_PIXEL_UNPACK_BUFFER,0);
    }
    ~EditorPickState() {
        for(int i=0;i<16;++i){glActiveTexture(GL_TEXTURE0+i);glBindTexture(GL_TEXTURE_2D,GLuint(textures[i]));}glActiveTexture(GLenum(active));
        for(int i=0;i<4;++i)glBindBufferBase(GL_SHADER_STORAGE_BUFFER,4+i,GLuint(buffers[i]));glBindBuffer(GL_SHADER_STORAGE_BUFFER,GLuint(ssbo));
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER,GLuint(drawFbo));glBindFramebuffer(GL_READ_FRAMEBUFFER,GLuint(readFbo));glBindRenderbuffer(GL_RENDERBUFFER,GLuint(rbo));
        glViewport(viewport[0],viewport[1],viewport[2],viewport[3]);glScissor(scissor[0],scissor[1],scissor[2],scissor[3]);
        glUseProgram(GLuint(program));glBindVertexArray(GLuint(vao));glDepthFunc(GLenum(depthFunc));glDepthMask(depthMask);
        glFrontFace(GLenum(frontFace));glCullFace(GLenum(cullMode));glColorMask(colorMask[0],colorMask[1],colorMask[2],colorMask[3]);
        glClearColor(clearColor[0],clearColor[1],clearColor[2],clearColor[3]);glClearDepthf(clearDepth);
        glPixelStorei(GL_PACK_ALIGNMENT,packAlign);glPixelStorei(GL_PACK_ROW_LENGTH,packRow);glPixelStorei(GL_PACK_SKIP_PIXELS,packX);glPixelStorei(GL_PACK_SKIP_ROWS,packY);
        glBindBuffer(GL_PIXEL_PACK_BUFFER,GLuint(packBuffer));glBindBuffer(GL_PIXEL_UNPACK_BUFFER,GLuint(unpackBuffer));
        for(std::size_t i=0;i<caps.size();++i){if(enabled[i])glEnable(caps[i]);else glDisable(caps[i]);}
    }
};
