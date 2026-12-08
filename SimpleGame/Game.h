#pragma once
#include "Canvas.h"
#include "GameWorld.h"
#include "Renderer.h"
#include "ActorRenderer.h"
#include "SpriteSheet.h"
#include "ModelRenderer.h"
#include "Input.h"
#include <set>

class Game : public ActorRenderer
{
public:

    Game(Renderer& renderer);
    GameWorld world;
    void Tick(float dt);
    void Render();
    void Key(unsigned char key, bool down);
    void Arrow(SpecialKey key, bool down);
    void Click(float x, float y);
    void Pointer(float x, float y);
    void MouseButton(float x, float y, bool down);
    void Wheel(int direction);
    void ClearInput();
    void SnapCamera();

    void SetRunning(bool value)
    {
        running = value;
    }

    bool WantsExit() const
    {
        return exitRequested;
    }

    float Zoom() const
    {
        return zoom;
    }

private:

    Renderer& renderer;
    Canvas canvas;
    SpriteSheet protagonist;
    SpriteSheet protagonistWalk;
    std::unique_ptr<ModelLibrary> modelLibrary;
    std::unique_ptr<ModelRenderer> modelRenderer;
    std::map<ActorId, ActorId> modelAttachments;
    std::set<ActorId> failedModels;
    std::set<ActorId> staticDrawn; // model actors already drawn by this frame's instanced batch
    std::string modelSession;
    uint64_t modelBindingRevision = uint64_t(-1);
    bool modelsEnabled = false, modelsFailed = false;
    GLuint sky = 0, portraits = 0;
    GLuint elysiumPortraits = 0, elysiumNavigation = 0;
    std::array<GLuint, PlanetRules::VillageCount> elysiumDistrictArt{};
    std::array<GLuint, 3> nemeaPortraits{}; // 아린, 로크, 피코 (transparent 3/4 body art)
    // Clip last requested for each 네메아 model, so state changes start a clip only once.
    std::map<ActorId, std::string> nemeaClips;
    float portraitAspect = .6f; // width / height of one atlas third
    Vec2 camera;
    float zoom = 1.08f, desiredZoom = 1.08f, typing = 0, arrival = 0;
    Renderer::ColorGrade grade;

    // Combat feedback: screen shake and red flash on hits, sparks on kills, dash afterimages.
    struct Spark
    {
        Vec2 grid, velocity;
        float height, rise, life, duration;
        Color color;
    };

    struct Afterimage
    {
        Vec2 grid;
        float life;
    };

    std::vector<Spark> sparks;
    std::vector<Afterimage> afterimages;
    float shake = 0, hitFlash = 0, afterimageTimer = 0, feedbackTime = 0;
    Vec2 shakeOffset;
    bool playerOccluded = false; // set while drawing when a building fades in front of Liv
    uint32_t effectSeed = 0x2545f491u;
    float restorePulse = 0;
    int lastRestored = 0;
    bool keys[256] = {}, arrows[4] = {}, running = false, exitRequested = false;
    size_t lastDialogueSize = 0;
    float objectAlpha = 1;
    Vec2 mouse = {900, 450};
    bool mouseHeld = false, mouseInside = false, shotPressed = false;
    Vec2 P(Vec2 grid, float z = 0) const;
    Vec2 MoveInput() const;
    Renderer::ColorGrade TargetGrade() const;
    void UpdateGrade(float dt);
    void UpdateFeedback(float dt);
    void DrawFeedback();
    void DrawOccludedPlayer();
    float EffectRandom();
    void BeginWorld(GameWorld next);
    void OnWorldReplaced(bool showArrival);
    void KeyTitle(unsigned char key);
    void KeyEnding(unsigned char key);
    void KeyDefeat(unsigned char key);
    void KeyUpgradeMenu(unsigned char key);
    void KeyDialogue(unsigned char key);
    void KeyExplore(unsigned char key);
    void Poly(Vec2 a, Vec2 b, Vec2 c, Vec2 d, Color color);
    void Box(Vec2 p, float w, float d, float z, float h, Color top, Color left, Color right);
    void Draw(const Prop& actor) override;
    void Draw(const ModelActor& actor) override;
    void ToggleModels();
    void ReloadModels();
    void UpdateModelBindings();
    void BeginLayer(RenderLayer layer) override;
    void DrawStaticModels();
    float ModelOpacity(const ModelActor& actor, const Prop* prop);
    bool HasModel(ActorId parent) const;
    void UpdateCharacterModels(bool resetMotion = false);
    void FaceRecoveryPartners();
    void FaceCaptainAim();
    ModelActor& AttachModel(ActorId parent, const ModelAssembly& assembly, float scale);
    bool InView(const Actor& actor) const override;
    void DrawTile(Vec2 position, int tile);
    void Draw(const Character& actor) override;
    void Draw(const Terrain& actor) override;
    void Draw(const SceneEffect& actor) override;
    void Draw(const Enemy& actor) override;
    void Draw(const Projectile& actor) override;
    void Draw(const Loot& actor) override;
    void Draw(const CombatText& actor) override;
    void Building(const Prop& prop);
    void DrawProp(const Prop& prop);
    void DrawCitizenIndicators(const Prop& prop);
    void Person(Vec2 foot, int kind, float size, bool moving, float phase = 0);
    enum class PortraitKind
    {
        Liv,
        Kael,
        Resident,
        Signal,
        // Row order of the Elysium atlas.
        Sera,
        Luna,
        Theo,
        Ian,
        Mira,
        Leon,
        // 네메아 illustrations, one texture each.
        Arin,
        Rook,
        Pico
    };
    void Portrait(float x, float y, float w, float h, PortraitKind kind, float opacity = 1);
    void WorldScene();
    void DrawEnemy(const Enemy& enemy);
    void DrawPlayerHitRing(const SceneEffect& effect);
    void DrawEnemyWarning(const Enemy& enemy);
    // 네메아 (GameNemea.cpp)
    void UpdateNemeaModels();
    void DrawNemeaWarning(const Enemy& enemy);
    void DrawNemeaWorld();
    void NemeaOverlay();
    void NemeaEnding();
    void DrawAimGuide();
    void CombatHUD();
    void ChapterOverlay();
    void UpgradeMenu();
    void Defeat();
    void HUD();
    void HudLowHealthWarning();
    void HudObjective();
    void HudMinimap();
    void HudObjectiveMarker();
    void HudPlayer();
    void HudSkills();
    void HudNotices();
    void HudRadio();
    PortraitKind SpeakerPortrait(const std::wstring& speaker) const;
    int MapVillageAt(Vec2 point) const;
    void Map(float x, float y, float w, float h, bool full);
    void MapScreen();
    void PauseMenu();
    void Dialogue();
    void Journal();
    void Title();
    void Ending();
    void Panel(float x, float y, float w, float h, float alpha = .88f);
    void Keycap(float x, float y, const std::wstring& key, bool active = false);
    void Paragraph(float x, float y, const std::wstring& text, float width, int size, Color color,
                   float lineHeight);
    void Marker(Vec2 p, Color color, float size = 7);
    void SoftShadow(Vec2 foot, float rx, float ry, float strength = 1);
    void CenterText(float x, float y, const std::wstring& text, int size, Color color,
                    bool bold = false);
    // Centered text with a dark 1px outline, for labels drawn over the bright world.
    void WorldText(float x, float y, const std::wstring& text, int size, Color color,
                   bool bold = false);
};
