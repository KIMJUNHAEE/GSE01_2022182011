#include "stdafx.h"
#include "Renderer.h"
#include "RenderStats.h"
#include "ShaderLoader.h"
#include "WindowMetrics.h"
#include "Dependencies\stb_image.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

Renderer::Renderer(int windowSizeX, int windowSizeY)
{
    Initialize(windowSizeX, windowSizeY);
}

Renderer::~Renderer()
{
    glDeleteBuffers(1, &m_VBORect);
    glDeleteBuffers(1, &m_VBOSprite);
    glDeleteBuffers(1, &m_VBOFullscreenQuad);
    glDeleteProgram(m_SolidRectShader);
    glDeleteProgram(m_SpriteShader);
    glDeleteProgram(m_BlurShader);
    glDeleteProgram(m_CompositeShader);
    glDeleteFramebuffers(1, &m_SceneFBO);
    glDeleteFramebuffers(2, m_BlurFBO);
    glDeleteTextures(1, &m_SceneColorTex);
    glDeleteRenderbuffers(1, &m_SceneDepth);
    ReleaseMultisampleTarget();
    glDeleteTextures(2, m_BlurTex);
    if (!m_LoadedTextures.empty())
    {
        glDeleteTextures((GLsizei)m_LoadedTextures.size(), m_LoadedTextures.data());
    }
}

void Renderer::Initialize(int windowSizeX, int windowSizeY)
{
    //Set window size
    m_WindowSizeX = windowSizeX;
    m_WindowSizeY = windowSizeY;

    //Load shaders
    m_SolidRectShader = CompileShaders("./Shaders/SolidRect.vs", "./Shaders/SolidRect.fs");
    m_SpriteShader = CompileShaders("./Shaders/Sprite.vs", "./Shaders/Sprite.fs");
    m_BlurShader = CompileShaders("./Shaders/PostProcess.vs", "./Shaders/Blur.fs");
    m_CompositeShader = CompileShaders("./Shaders/PostProcess.vs", "./Shaders/Composite.fs");

    //Create VBOs
    CreateVertexBufferObjects();
    CreateSpriteVertexBufferObjects();
    CreateFullscreenQuad();
    CreateFramebuffers();

    //Allow textures with transparent/semi-transparent pixels (sprites) to blend with what's already drawn
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    if (m_SolidRectShader > 0 && m_VBORect > 0 && m_SpriteShader > 0 && m_VBOSprite > 0 &&
        m_BlurShader > 0 && m_CompositeShader > 0 && m_SceneFBO > 0)
    {
        m_Initialized = true;
    }
}

bool Renderer::IsInitialized()
{
    return m_Initialized;
}

void Renderer::CreateVertexBufferObjects()
{
    float rect[] = {
        -1.f / m_WindowSizeX, -1.f / m_WindowSizeY, 0.f,
        -1.f / m_WindowSizeX, 1.f / m_WindowSizeY,  0.f,
        1.f / m_WindowSizeX,  1.f / m_WindowSizeY,  0.f, //Triangle1
        -1.f / m_WindowSizeX, -1.f / m_WindowSizeY, 0.f,
        1.f / m_WindowSizeX,  1.f / m_WindowSizeY,  0.f,
        1.f / m_WindowSizeX,  -1.f / m_WindowSizeY, 0.f, //Triangle2
    };

    glGenBuffers(1, &m_VBORect);
    glBindBuffer(GL_ARRAY_BUFFER, m_VBORect);
    glBufferData(GL_ARRAY_BUFFER, sizeof(rect), rect, GL_STATIC_DRAW);
}

void Renderer::CreateSpriteVertexBufferObjects()
{
    // Same unit quad as the solid rect, but each vertex also carries a UV coordinate.
    // Layout per vertex: x, y, z, u, v
    float quad[] = {
        -1.f / m_WindowSizeX, -1.f / m_WindowSizeY, 0.f, 0.f, 0.f,
        -1.f / m_WindowSizeX, 1.f / m_WindowSizeY,  0.f, 0.f, 1.f,
        1.f / m_WindowSizeX,  1.f / m_WindowSizeY,  0.f, 1.f, 1.f, //Triangle1

        -1.f / m_WindowSizeX, -1.f / m_WindowSizeY, 0.f, 0.f, 0.f,
        1.f / m_WindowSizeX,  1.f / m_WindowSizeY,  0.f, 1.f, 1.f,
        1.f / m_WindowSizeX,  -1.f / m_WindowSizeY, 0.f, 1.f, 0.f, //Triangle2
    };

    glGenBuffers(1, &m_VBOSprite);
    glBindBuffer(GL_ARRAY_BUFFER, m_VBOSprite);
    glBufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STATIC_DRAW);
}

void Renderer::CreateFullscreenQuad()
{
    // A quad spanning the full NDC range (-1..1), used by post-process passes
    // that don't need per-draw position/scale - just the whole screen.
    float quad[] = {
        -1.f, -1.f, 0.f, 0.f, 0.f, -1.f, 1.f, 0.f, 0.f, 1.f, 1.f, 1.f,  0.f, 1.f, 1.f,

        -1.f, -1.f, 0.f, 0.f, 0.f, 1.f,  1.f, 0.f, 1.f, 1.f, 1.f, -1.f, 0.f, 1.f, 0.f,
    };

    glGenBuffers(1, &m_VBOFullscreenQuad);
    glBindBuffer(GL_ARRAY_BUFFER, m_VBOFullscreenQuad);
    glBufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STATIC_DRAW);
}

GLuint Renderer::CreateRenderTexture(int width, int height)
{
    GLuint tex;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    // Sized format: the MSAA resolve blit requires the same format on both ends.
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);
    return tex;
}

void Renderer::CreateFramebuffers()
{
    // Full-resolution target the normal scene gets drawn into.
    m_SceneColorTex = CreateRenderTexture(m_WindowSizeX, m_WindowSizeY);
    m_SceneWidth = m_WindowSizeX;
    m_SceneHeight = m_WindowSizeY;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &m_MaxTextureSize);
    glGenFramebuffers(1, &m_SceneFBO);
    glBindFramebuffer(GL_FRAMEBUFFER, m_SceneFBO);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_SceneColorTex, 0);
    glGenRenderbuffers(1, &m_SceneDepth);
    glBindRenderbuffer(GL_RENDERBUFFER, m_SceneDepth);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, m_WindowSizeX, m_WindowSizeY);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, m_SceneDepth);
    glBindRenderbuffer(GL_RENDERBUFFER, 0);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
    {
        std::cout << "Scene framebuffer is incomplete.. \n";
        throw std::runtime_error("Scene framebuffer is incomplete");
    }

    // Small ping-pong targets for the separable blur (downsampled - the blur
    // doesn't need full resolution and this keeps it cheap).
    for (int i = 0; i < 2; i++)
    {
        m_BlurTex[i] = CreateRenderTexture(m_BlurWidth, m_BlurHeight);
        glGenFramebuffers(1, &m_BlurFBO[i]);
        glBindFramebuffer(GL_FRAMEBUFFER, m_BlurFBO[i]);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_BlurTex[i],
                               0);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        {
            std::cout << "Blur framebuffer " << i << " is incomplete.. \n";
            throw std::runtime_error("Blur framebuffer is incomplete");
        }
    }

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void Renderer::DrawFullscreenQuad(GLuint shader)
{
    glBindBuffer(GL_ARRAY_BUFFER, m_VBOFullscreenQuad);

    int attribPosition = glGetAttribLocation(shader, "a_Position");
    int attribTexCoord = glGetAttribLocation(shader, "a_TexCoord");

    glEnableVertexAttribArray(attribPosition);
    glVertexAttribPointer(attribPosition, 3, GL_FLOAT, GL_FALSE, sizeof(float) * 5, 0);

    glEnableVertexAttribArray(attribTexCoord);
    glVertexAttribPointer(attribTexCoord, 2, GL_FLOAT, GL_FALSE, sizeof(float) * 5,
                          (void*)(sizeof(float) * 3));

    glDrawArrays(GL_TRIANGLES, 0, 6);
    const char* label = shader == m_BlurShader        ? "PostProcess/Blur"
                        : shader == m_CompositeShader ? "PostProcess/Composite"
                                                      : "PostProcess/Other";
    RenderStats::DrawCall(label, 1, RenderStats::FlushReason::Other);

    glDisableVertexAttribArray(attribPosition);
    glDisableVertexAttribArray(attribTexCoord);
}

void Renderer::BeginSceneCapture()
{
    ResizeSceneTarget();
    glBindFramebuffer(GL_FRAMEBUFFER, m_SceneSamples > 1 ? m_MsaaFBO : m_SceneFBO);
    glViewport(0, 0, m_SceneWidth, m_SceneHeight);
}

void Renderer::SetColorGrade(const ColorGrade& grade)
{
    m_Grade = grade;
}

void Renderer::SetSceneSamples(int samples)
{
    GLint maximum = 0;
    glGetIntegerv(GL_MAX_SAMPLES, &maximum);
    m_RequestedSamples = samples > 1 ? (std::min)(samples, (int)maximum) : 0;
}

int Renderer::SceneSamples() const
{
    return m_SceneSamples;
}

void Renderer::ReleaseMultisampleTarget()
{
    glDeleteFramebuffers(1, &m_MsaaFBO);
    glDeleteRenderbuffers(1, &m_MsaaColor);
    glDeleteRenderbuffers(1, &m_MsaaDepth);
    m_MsaaFBO = m_MsaaColor = m_MsaaDepth = 0;
    m_SceneSamples = 0;
}

void Renderer::ResizeMultisampleTarget(int width, int height)
{
    if (m_RequestedSamples <= 1)
    {
        ReleaseMultisampleTarget();
        return;
    }
    if (!m_MsaaFBO)
    {
        glGenFramebuffers(1, &m_MsaaFBO);
        glGenRenderbuffers(1, &m_MsaaColor);
        glGenRenderbuffers(1, &m_MsaaDepth);
    }
    glBindRenderbuffer(GL_RENDERBUFFER, m_MsaaColor);
    glRenderbufferStorageMultisample(GL_RENDERBUFFER, m_RequestedSamples, GL_RGBA8, width, height);
    glBindRenderbuffer(GL_RENDERBUFFER, m_MsaaDepth);
    glRenderbufferStorageMultisample(GL_RENDERBUFFER, m_RequestedSamples, GL_DEPTH_COMPONENT24,
                                     width, height);
    glBindRenderbuffer(GL_RENDERBUFFER, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, m_MsaaFBO);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, m_MsaaColor);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, m_MsaaDepth);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
    {
        // Anti-aliasing is optional: fall back to the single-sample scene instead of failing.
        std::cout << "[Display] multisample scene unavailable, anti-aliasing off\n";
        ReleaseMultisampleTarget();
        m_RequestedSamples = 0;
    }
    else
    {
        m_SceneSamples = m_RequestedSamples;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void Renderer::ResizeBlurTargets(int sceneWidth, int sceneHeight)
{
    const int height =
        std::clamp(int(std::round(BLUR_WIDTH * double(sceneHeight) / sceneWidth)), 32, 1024);
    if (height == m_BlurHeight)
    {
        return;
    }
    m_BlurWidth = BLUR_WIDTH;
    m_BlurHeight = height;
    for (GLuint texture : m_BlurTex)
    {
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, m_BlurWidth, m_BlurHeight, 0, GL_RGBA,
                     GL_UNSIGNED_BYTE, nullptr);
    }
    glBindTexture(GL_TEXTURE_2D, 0);
}

void Renderer::ResolveScene()
{
    if (m_SceneSamples <= 1)
    {
        return;
    }
    glBindFramebuffer(GL_READ_FRAMEBUFFER, m_MsaaFBO);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, m_SceneFBO);
    glBlitFramebuffer(0, 0, m_SceneWidth, m_SceneHeight, 0, 0, m_SceneWidth, m_SceneHeight,
                      GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

CanvasView Renderer::View() const
{
    return CanvasView::Fit(m_OutputX, m_OutputY);
}

int Renderer::SceneWidth() const
{
    return m_SceneWidth;
}

int Renderer::SceneHeight() const
{
    return m_SceneHeight;
}

void Renderer::ResizeSceneTarget()
{
    // Render the world at the monitor's native resolution, so 1440p and 4K stay sharp. Only the
    // GPU's texture size limit can shrink it. Resize only at a frame boundary.
    const double scale = (std::min)({1.0, double(m_MaxTextureSize) / m_OutputX,
                                     double(m_MaxTextureSize) / m_OutputY});
    const int width = (std::max)(1, int(std::round(m_OutputX * scale)));
    const int height = (std::max)(1, int(std::round(m_OutputY * scale)));
    const bool sameSize = width == m_SceneWidth && height == m_SceneHeight;
    if (sameSize && m_RequestedSamples == m_SceneSamples)
    {
        return;
    }
    if (sameSize)
    {
        ResizeMultisampleTarget(width, height);
        return;
    }
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, m_SceneColorTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glBindRenderbuffer(GL_RENDERBUFFER, m_SceneDepth);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, width, height);
    glBindRenderbuffer(GL_RENDERBUFFER, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, m_SceneFBO);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
    {
        throw std::runtime_error("Resized scene framebuffer is incomplete");
    }
    m_SceneWidth = width;
    m_SceneHeight = height;
    ResizeMultisampleTarget(width, height);
    ResizeBlurTargets(width, height);
    std::cout << "[Display] output " << m_OutputX << 'x' << m_OutputY << " / scene " << width << 'x'
              << height << " / MSAA " << m_SceneSamples << "x / HUD native / adaptive aspect\n";
}

void Renderer::EndSceneCaptureAndComposite(float bloomIntensity, float vignetteStrength,
                                           float vignetteBlur)
{
    auto& display = RenderStats::DisplayInfo();
    display.outputWidth = m_OutputX;
    display.outputHeight = m_OutputY;
    display.sceneWidth = m_SceneWidth;
    display.sceneHeight = m_SceneHeight;
    display.samples = m_SceneSamples;
    display.blurWidth = m_BlurWidth;
    display.blurHeight = m_BlurHeight;
    display.exposure = m_Grade.exposure;
    display.saturation = m_Grade.saturation;
    display.tintR = m_Grade.tintR;
    display.tintG = m_Grade.tintG;
    display.tintB = m_Grade.tintB;
    ResolveScene();
    glDisable(GL_BLEND);
    // Separable Gaussian blur of the captured scene, ping-ponged a few times
    // between two small offscreen targets for a soft, wide result. The final
    // blurred image does double duty: it's used both as a cheap bloom/glow
    // source (added back in additively, weighted by its own brightness so it
    // concentrates around bright lights) and as the "blurry edges" vignette.
    glUseProgram(m_BlurShader);
    glUniform1i(glGetUniformLocation(m_BlurShader, "u_Texture"), 0);
    glActiveTexture(GL_TEXTURE0);

    glBindFramebuffer(GL_FRAMEBUFFER, m_BlurFBO[0]);
    glViewport(0, 0, m_BlurWidth, m_BlurHeight);
    glBindTexture(GL_TEXTURE_2D, m_SceneColorTex);
    glUniform2f(glGetUniformLocation(m_BlurShader, "u_TexelSize"), 1.f / m_SceneWidth,
                1.f / m_SceneHeight);
    glUniform2f(glGetUniformLocation(m_BlurShader, "u_Direction"), 1.f, 0.f);
    DrawFullscreenQuad(m_BlurShader);

    GLuint texelUniform = glGetUniformLocation(m_BlurShader, "u_TexelSize");
    GLuint dirUniform = glGetUniformLocation(m_BlurShader, "u_Direction");
    // Wider taps over more passes give the same soft radius as before, but at a higher
    // resolution: no blocky, flickering glow on large screens.
    const float spread = 2.f;
    glUniform2f(texelUniform, spread / m_BlurWidth, spread / m_BlurHeight);

    const int EXTRA_PASSES = 4;
    int srcIndex = 0;
    for (int i = 0; i < 1 + EXTRA_PASSES; i++)
    {
        int dstIndex = 1 - srcIndex;

        glBindFramebuffer(GL_FRAMEBUFFER, m_BlurFBO[dstIndex]);
        glBindTexture(GL_TEXTURE_2D, m_BlurTex[srcIndex]);
        glUniform2f(dirUniform, 0.f, 1.f);
        DrawFullscreenQuad(m_BlurShader);

        srcIndex = dstIndex;
        dstIndex = 1 - srcIndex;

        glBindFramebuffer(GL_FRAMEBUFFER, m_BlurFBO[dstIndex]);
        glBindTexture(GL_TEXTURE_2D, m_BlurTex[srcIndex]);
        glUniform2f(dirUniform, 1.f, 0.f);
        DrawFullscreenQuad(m_BlurShader);

        srcIndex = dstIndex;
    }

    // Composite scene + blurred pass onto the real backbuffer.
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, m_OutputX, m_OutputY);
    glClearColor(0.012f, 0.02f, 0.025f, 1);
    glClear(GL_COLOR_BUFFER_BIT);

    glUseProgram(m_CompositeShader);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, m_SceneColorTex);
    glUniform1i(glGetUniformLocation(m_CompositeShader, "u_Scene"), 0);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, m_BlurTex[srcIndex]);
    glUniform1i(glGetUniformLocation(m_CompositeShader, "u_Blurred"), 1);

    glUniform1f(glGetUniformLocation(m_CompositeShader, "u_BloomIntensity"), bloomIntensity);
    glUniform1f(glGetUniformLocation(m_CompositeShader, "u_VignetteStrength"), vignetteStrength);
    glUniform1f(glGetUniformLocation(m_CompositeShader, "u_VignetteBlur"), vignetteBlur);
    glUniform1f(glGetUniformLocation(m_CompositeShader, "u_Exposure"), m_Grade.exposure);
    glUniform1f(glGetUniformLocation(m_CompositeShader, "u_Saturation"), m_Grade.saturation);
    glUniform3f(glGetUniformLocation(m_CompositeShader, "u_Tint"), m_Grade.tintR, m_Grade.tintG,
                m_Grade.tintB);

    DrawFullscreenQuad(m_CompositeShader);

    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, 0);
    glEnable(GL_BLEND);
}

void Renderer::SetOutputSize(int width, int height)
{
    m_OutputX = (std::max)(1, width);
    m_OutputY = (std::max)(1, height);
}

GLuint Renderer::CompileShaders(const char* filenameVS, const char* filenameFS)
{
    try
    {
        return LoadShaderProgram(filenameVS, filenameFS);
    }
    catch (const std::exception& error)
    {
        // Preserve initialization's failure flag so existing programs are cleaned up normally.
        std::cerr << error.what() << std::endl;
        return 0;
    }
}

void Renderer::DrawSolidRect(float x, float y, float z, float size, float r, float g, float b,
                             float a)
{
    float newX, newY;

    GetGLPosition(x, y, &newX, &newY);

    //Program select
    glUseProgram(m_SolidRectShader);

    glUniform4f(glGetUniformLocation(m_SolidRectShader, "u_Trans"), newX, newY, 0, size);
    glUniform4f(glGetUniformLocation(m_SolidRectShader, "u_Color"), r, g, b, a);

    int attribPosition = glGetAttribLocation(m_SolidRectShader, "a_Position");
    glEnableVertexAttribArray(attribPosition);
    glBindBuffer(GL_ARRAY_BUFFER, m_VBORect);
    glVertexAttribPointer(attribPosition, 3, GL_FLOAT, GL_FALSE, sizeof(float) * 3, 0);

    glDrawArrays(GL_TRIANGLES, 0, 6);
    RenderStats::DrawCall("Legacy/SolidRect", 1, RenderStats::FlushReason::Other);

    glDisableVertexAttribArray(attribPosition);
}

void Renderer::GetGLPosition(float x, float y, float* newX, float* newY)
{
    // Offset by the camera first so (x, y) is treated as a world-space position,
    // then convert the camera-relative position into NDC screen space.
    *newX = (x - m_CameraX) * 2.f / m_WindowSizeX;
    *newY = (y - m_CameraY) * 2.f / m_WindowSizeY;
}

void Renderer::SetCameraPosition(float x, float y)
{
    m_CameraX = x;
    m_CameraY = y;
}

GLuint Renderer::LoadTexture(const char* filename)
{
    // Flip on load: image files store row 0 at the top, but OpenGL texture
    // coordinate (0,0) is the bottom-left corner.
    stbi_set_flip_vertically_on_load(true);

    int width, height, channels;
    unsigned char* data = stbi_load(filename, &width, &height, &channels, STBI_rgb_alpha);
    if (data == NULL)
    {
        std::cout << filename << " texture loading failed.. \n";
        return 0;
    }

    GLuint textureId;
    glGenTextures(1, &textureId);
    glBindTexture(GL_TEXTURE_2D, textureId);

    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    // Nearest filtering keeps the pixel-art sprites and bitmap font crisp
    // instead of blurring them when scaled.
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);

    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, data);

    stbi_image_free(data);
    glBindTexture(GL_TEXTURE_2D, 0);

    m_LoadedTextures.push_back(textureId);
    return textureId;
}

void Renderer::DrawSprite(float x, float y, float z, float width, float height, GLuint textureId,
                          float alpha, float r, float g, float b)
{
    DrawSpriteRegion(x, y, z, width, height, textureId, 0.f, 0.f, 1.f, 1.f, alpha, r, g, b);
}

void Renderer::DrawSpriteRegion(float x, float y, float z, float width, float height,
                                GLuint textureId, float u0, float v0, float u1, float v1,
                                float alpha, float r, float g, float b)
{
    float newX, newY;

    GetGLPosition(x, y, &newX, &newY);

    glUseProgram(m_SpriteShader);

    glUniform4f(glGetUniformLocation(m_SpriteShader, "u_Trans"), newX, newY, width, height);
    glUniform4f(glGetUniformLocation(m_SpriteShader, "u_UVRect"), u0, v0, u1 - u0, v1 - v0);
    glUniform1f(glGetUniformLocation(m_SpriteShader, "u_Alpha"), alpha);
    glUniform3f(glGetUniformLocation(m_SpriteShader, "u_ColorTint"), r, g, b);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, textureId);
    glUniform1i(glGetUniformLocation(m_SpriteShader, "u_Texture"), 0);

    int attribPosition = glGetAttribLocation(m_SpriteShader, "a_Position");
    int attribTexCoord = glGetAttribLocation(m_SpriteShader, "a_TexCoord");

    glBindBuffer(GL_ARRAY_BUFFER, m_VBOSprite);

    glEnableVertexAttribArray(attribPosition);
    glVertexAttribPointer(attribPosition, 3, GL_FLOAT, GL_FALSE, sizeof(float) * 5, 0);

    glEnableVertexAttribArray(attribTexCoord);
    glVertexAttribPointer(attribTexCoord, 2, GL_FLOAT, GL_FALSE, sizeof(float) * 5,
                          (void*)(sizeof(float) * 3));

    glDrawArrays(GL_TRIANGLES, 0, 6);
    RenderStats::DrawCall("Legacy/SpriteRegion", 1, RenderStats::FlushReason::Other);

    glDisableVertexAttribArray(attribPosition);
    glDisableVertexAttribArray(attribTexCoord);

    glBindTexture(GL_TEXTURE_2D, 0);
}
