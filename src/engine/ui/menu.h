#pragma once
#include <string>
#include <vector>
#include <map>
#include <array>
#include "bsp_l.h"
#include "prop_static.h"
#include <GLFW/glfw3.h>

struct EngineSettings {
    int keyForward = GLFW_KEY_W;
    int keyBack = GLFW_KEY_S;
    int keyLeft = GLFW_KEY_A;
    int keyRight = GLFW_KEY_D;
    int keyJump = GLFW_KEY_SPACE;
    int keyCrouch = GLFW_KEY_LEFT_CONTROL;
    int keySprint = GLFW_KEY_LEFT_SHIFT;
    int keyUse = GLFW_KEY_E;
    int keyFlashlight = GLFW_KEY_F;
    int keyReload = GLFW_KEY_R;
    float sensitivity = 1.0f;
    bool invertY = false;
    float volume = 1.0f;
    int windowMode = 0;
    int resolutionWidth = 0;
    int resolutionHeight = 0;
    int chunkRadius = 3;
};

extern EngineSettings g_engineSettings;
void LoadEngineSettings(const std::string& gameDirectory);
void SaveEngineSettings(const std::string& gameDirectory);
std::string GlfwKeyLabel(int key);

struct MenuChapter {
    std::string name;
    std::string mapName;
    std::string image;
    int number = 0;
};

enum class MenuResult {
    None,
    Resume,
    StartGame,
    MainMenu,
    Quit
};

class Menu_L {
public:
    Menu_L() = default;
    ~Menu_L();

    bool init(GLFWwindow* window, Texture_L* fileSystem,
              const std::string& gameDirectory, const std::string& gameTitle);
    void shutdown();

    MenuResult runMainMenu(GLFWwindow* window);
    MenuResult runPauseMenu(GLFWwindow* window);
    void captureCurrentFrame(int width, int height);
    void renderConsoleOverlay(int width, int height);
    void handleConsoleOverlayInput(GLFWwindow* window, int width, int height);
    void handleCharInput(unsigned int codepoint);
    void addHostScroll(double yoffset);

    const std::string& selectedMap() const { return selectedMapName; }
    const std::vector<MenuChapter>& getChapters() const { return chapters; }
    bool hostGameRequested() const { return hostGameRequested_; }
    void setPlayerNick(const std::string& nick) { playerNick = nick.empty() ? "Player" : nick; }
    const std::string& getPlayerNick() const { return playerNick; }
    int hostPort() const;
    const std::string& hostModel() const { return hostModelPath; }
    void clearHostGameRequest() { hostGameRequested_ = false; }

private:
    enum class DialogKind { None, Chapters, Empty, Host, Settings };

    struct TextureRef {
        unsigned int id = 0;
        int width = 1;
        int height = 1;
        bool owned = false;
    };

    struct Font {
        unsigned int listBase = 0;
        void* hfont = nullptr;
        int pixelHeight = 16;
        bool valid = false;
    };

    GLFWwindow* ownerWindow = nullptr;
    Texture_L* fileSystem = nullptr;
    std::string gameDirectory;
    std::string title;

    std::vector<MenuChapter> chapters;
    std::vector<TextureRef> backgroundTextures;
    std::vector<TextureRef> chapterTextures;
    TextureRef whiteTexture;

    unsigned int pauseFrameTexture = 0;
    int pauseFrameWidth = 0;
    int pauseFrameHeight = 0;

    Font fontTitle;
    Font fontMenu;
    Font fontSmall;
    Font fontTiny;
    bool fontsReady = false;
    bool resourcesActive = false;
    BSP_L previewMap;
    PropStatic_L previewProps;
    bool previewMapLoaded = false;
    Vec3 previewCameraPos{0,0,0};
    Vec3 previewCameraAngles{0,0,0};

    std::string selectedMapName;
    size_t selectedChapter = 0;
    size_t hostMapIndex = 0;
    size_t hostMapScroll = 0;
    bool hostDropdownOpen = false;
    bool hostGameRequested_ = false;
    int hostField = 0;
    std::string hostPortText = "27015";
    std::string hostModelPath = "models/player.mdl";
    std::string playerNick = "Player";
    bool hostPasteWasDown = false;
    bool hostBackspaceWasDown = false;
    std::array<bool, 10> hostDigitWasDown{};
    size_t chapterPageStart = 0;
    int mainSelection = 0;
    int settingsTab = 0;
    int settingsRebind = -1;
    std::array<bool, 512> settingsKeyDown{};
    float settingsMouseX = 0.0f;
    float settingsMouseY = 0.0f;

    bool pauseMode = false;
    DialogKind dialog = DialogKind::None;
    std::string dialogTitle;
    float dialogX = 0.0f;
    float dialogY = 0.0f;
    float dialogW = 0.0f;
    float dialogH = 0.0f;
    bool draggingDialog = false;
    bool consoleDragging = false;
    bool consoleResizing = false;
    bool consoleMouseWasDown = false;
    float consoleX = 42.0f;
    float consoleY = 42.0f;
    float consoleW = 760.0f;
    float consoleH = 500.0f;
    float consoleDragOffsetX = 0.0f;
    float consoleDragOffsetY = 0.0f;
    float dragOffsetX = 0.0f;
    float dragOffsetY = 0.0f;

    int pressedControl = -1;
    bool mouseWasDown = false;
    bool upWasDown = false;
    bool downWasDown = false;
    bool leftWasDown = false;
    bool rightWasDown = false;
    bool enterWasDown = false;
    bool escapeWasDown = false;

    double backgroundTime = 0.0;
    int backgroundIndex = 0;
    int pressedFrame = 0;

    void loadContent();
    void loadChapters();
    void loadBackgrounds();
    void loadMenuPreview();
    bool findPreviewCamera();
    void renderPreview3D(int width, int height);
    TextureRef loadTextureCandidates(const std::vector<std::string>& candidates);
    TextureRef loadRawImage(const std::string& relativePath);
    TextureRef loadMaterialTexture(const std::string& materialBase);
    bool fileExists(const std::string& relativePath) const;
    void scanTextureFiles(const std::string& keyword, std::vector<std::string>& outCandidates) const;
    void scanDiskTextureFiles(const std::string& keyword, std::vector<std::string>& outCandidates) const;

    bool initFonts();
    void destroyFonts();
    void destroyOwnedTextures();
    TextureRef createWhiteTexture();
    unsigned int resolveChapterTexture(size_t index);

    void begin2D(int width, int height, bool clear);
    void end2D();
    void drawTexture(const TextureRef& tex, float x, float y, float w, float h,
                     float alpha = 1.0f, bool crop = true, bool sourceBottomUp = false);
    void drawRect(float x, float y, float w, float h,
                  float r, float g, float b, float alpha);
    void drawRoundedRect(float x, float y, float w, float h, float radius,
                         float r, float g, float b, float alpha);
    void drawLine(float x1, float y1, float x2, float y2, float width, float alpha);
    void drawText(const std::string& text, float x, float y, const Font& font,
                  float r, float g, float b, float alpha = 1.0f);
    float textWidth(const std::string& text, const Font& font) const;

    void renderMainMenu(int width, int height);
    void renderDialog(int width, int height);
    void renderChapterSelector(int width, int height);
    void renderEmptyDialog(int width, int height);
    void renderHostDialog(int width, int height);
    void renderSettingsDialog(int width, int height);
    void renderPauseFrame(int width, int height);

    bool handleMenuInput(GLFWwindow* window, int width, int height, MenuResult& result);
    bool handleDialogInput(GLFWwindow* window, int width, int height, MenuResult& result);

    void openChapterSelector(int width, int height);
    void openEmptyDialog(const std::string& titleText, int width, int height);
    void openHostDialog(int width, int height);
    void openSettingsDialog(int width, int height);
    void applyVideoSettings();
    void updateSettingControl(int control);
    void closeDialog();
    void selectCurrentChapter();
    void centerDialog(int width, int height);
    void clampDialog(int width, int height);

    int hitMainControl(float mx, float my, int width, int height) const;
    int hitDialogControl(float mx, float my, int width, int height) const;
    bool pointIn(float px, float py, float x, float y, float w, float h) const;
    bool isKeyPressed(GLFWwindow* window, int key) const;
    void activateMainControl(int control, int width, int height, MenuResult& result);
    void activateDialogControl(int control, int width, int height, MenuResult& result);

    static bool keyPressed(GLFWwindow* window, int key);
    static std::string upperTitle(std::string text);
};