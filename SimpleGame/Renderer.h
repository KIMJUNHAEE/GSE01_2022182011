#pragma once

#include <string>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <vector>

#include "Dependencies\glew.h"
#include "WindowMetrics.h"

class Renderer
{
public:

    Renderer(int windowSizeX, int windowSizeY);
    ~Renderer();

    bool IsInitialized();
    void DrawSolidRect(float x, float y, float z, float size, float r, float g, float b, float a);

    // Loads an image file (png/jpg/bmp/tga...) as a GL texture. Returns 0 on failure.
    GLuint LoadTexture(const char* filename);
    void DrawSprite(float x, float y, float z, float width, float height, GLuint textureId,
                    float alpha = 1.0f, float r = 1.0f, float g = 1.0f, float b = 1.0f);

    // Draws only a UV sub-rectangle of the texture (u0,v0)-(u1,v1) instead of the
    // whole thing. Used for sprite atlases/bitmap fonts; DrawSprite is just this
    // with the full-texture rect (0,0)-(1,1). r/g/b tint the texture (white = no tint).
    void DrawSpriteRegion(float x, float y, float z, float width, float height, GLuint textureId,
                          float u0, float v0, float u1, float v1, float alpha = 1.0f,
                          float r = 1.0f, float g = 1.0f, float b = 1.0f);

    // DrawSolidRect/DrawSprite take world-space coordinates; the camera position is
    // subtracted before converting to screen space, so setting the camera to the
    // player's world position keeps the player centered as the world scrolls.
    void SetCameraPosition(float x, float y);
    void SetOutputSize(int width, int height);
    CanvasView View() const;
    int SceneWidth() const;
    int SceneHeight() const;

    // Multisample anti-aliasing for the world scene (0 or 1 = off). Clamped to what the GPU
    // supports and applied at the next BeginSceneCapture(). Pixel-exact verification keeps it off,
    // because a multisampled scene cannot be read back directly.
    void SetSceneSamples(int samples);
    int SceneSamples() const;

    // Post-processing: redirects DrawSolidRect/DrawSprite calls into an offscreen
    // scene texture instead of the screen. Call this, do the frame's normal world
    // drawing, then call EndSceneCaptureAndComposite() to blur+composite that
    // texture (bloom/glow + blurred, darkened vignette) onto the real screen.
    // Anything drawn AFTER EndSceneCaptureAndComposite() (e.g. HUD text) goes
    // straight to the screen, unaffected by the blur.
    // Final color treatment applied in the composite pass (filmic tone curve + grade).
    struct ColorGrade
    {
        float exposure = 1, saturation = 1;
        float tintR = 1, tintG = 1, tintB = 1;
    };

    void SetColorGrade(const ColorGrade& grade);
    void BeginSceneCapture();
    void EndSceneCaptureAndComposite(float bloomIntensity = 0.45f, float vignetteStrength = 0.55f,
                                     float vignetteBlur = 0.55f);

private:

    void Initialize(int windowSizeX, int windowSizeY);
    GLuint CompileShaders(const char* filenameVS, const char* filenameFS);
    void CreateVertexBufferObjects();
    void CreateSpriteVertexBufferObjects();
    void GetGLPosition(float x, float y, float* newX, float* newY);

    void CreateFullscreenQuad();
    void CreateFramebuffers();
    void ResizeSceneTarget();
    void ResizeMultisampleTarget(int width, int height);
    void ReleaseMultisampleTarget();
    void ResolveScene();
    void ResizeBlurTargets(int sceneWidth, int sceneHeight);
    GLuint CreateRenderTexture(int width, int height);
    void DrawFullscreenQuad(GLuint shader);

    bool m_Initialized = false;

    unsigned int m_WindowSizeX = 0;
    unsigned int m_WindowSizeY = 0;

    GLuint m_VBORect = 0;
    GLuint m_SolidRectShader = 0;

    GLuint m_VBOSprite = 0;
    GLuint m_SpriteShader = 0;

    float m_CameraX = 0.f;
    float m_CameraY = 0.f;

    // Post-processing (bloom + blurred vignette)
    GLuint m_VBOFullscreenQuad = 0;
    GLuint m_BlurShader = 0;
    GLuint m_CompositeShader = 0;

    GLuint m_SceneFBO = 0;
    GLuint m_SceneColorTex = 0;
    GLuint m_SceneDepth = 0;
    int m_SceneWidth = 0, m_SceneHeight = 0;
    GLuint m_MsaaFBO = 0, m_MsaaColor = 0, m_MsaaDepth = 0;
    int m_RequestedSamples = 0, m_SceneSamples = 0;
    ColorGrade m_Grade;
    GLint m_MaxTextureSize = 0;

    // Blur targets follow the screen's aspect ratio, so bloom stays round on 16:9/ultrawide.
    static const int BLUR_WIDTH = 320;
    int m_BlurWidth = BLUR_WIDTH, m_BlurHeight = 200;
    GLuint m_BlurFBO[2] = {0, 0};
    GLuint m_BlurTex[2] = {0, 0};
    int m_OutputX = 1440, m_OutputY = 900;
    std::vector<GLuint> m_LoadedTextures;
};
