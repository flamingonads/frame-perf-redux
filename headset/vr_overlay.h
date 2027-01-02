// The connection to OpenVR, the performance panel on the head or a wrist (controller), the dashboard's settings panel, frame times.
#pragma once

#include <utility>

#include "config.h"
#include "detached.h"
#include "history.h"
#include "placement.h"
#include "retired.h"
#include "mic_control.h"
#include "mic_levels.h"
#include "pc_link.h"
#include "process_scan.h"
#include "touch_ball.h"
#include "touch_card.h"
#include "vk_texture.h"

#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <string>
#include <vector>

/** Pointer actions on the dashboard's settings panel (px, from the image's upper left). */
struct PointerInput {
    enum class Type { Move, Down, Up, Leave, Scroll };  // Scroll: VREvent_ScrollSmooth (the layout editor's columns)
    Type type;
    double x = 0.0;
    double y = 0.0;
    double scrollDy = 0.0;  ///< Scroll's ydelta
};

/**
 * What tells whether the settings panel (this app's dashboard tab) is visible.
 */
struct SettingsVisibility {
    bool dashboardVisible = false;  ///< IVROverlay::IsDashboardVisible() (the dashboard is open at all)
    bool activeTab = false;         ///< IVROverlay::IsActiveDashboardOverlay(settings panel) (this app's tab is selected)
    bool overlayVisible = false;    ///< IVROverlay::IsOverlayVisible(settings panel)

    /**
     * Is it really visible? An open dashboard alone doesn't count.
     * @return true if all three are true
     */
    bool visible() const { return dashboardVisible && activeTab && overlayVisible; }
};

/** What pollEvents() found. */
struct VrEvents {
    bool quit = false;                  ///< SteamVR asked to quit (VREvent_Quit, SteamVR itself is ending)
    bool closeRequested = false;        ///< Close was pressed on the dashboard icon (VREvent_OverlayClosed)
    std::vector<PointerInput> pointer;  ///< actions on the settings panel (in the order they came)
    bool keyboardDone = false;          ///< Done on the keyboard showKeyboard() opened; keyboardText has the text
    std::string keyboardText;
    bool keyboardClosed = false;        ///< the keyboard closed without Done
    bool sceneAppChanged = false;       ///< VREvent_SceneApplicationChanged arrived: re-query the scene app
    std::vector<GrabInput> grab;        ///< laser presses on the panel while it's pinned in the room
    bool dashboardClosed = false;       ///< VREvent_DashboardDeactivated

    /** Drops the events and keeps the array's capacity for the next read. */
    void clear() {
        quit = closeRequested = keyboardDone = keyboardClosed = sceneAppChanged = dashboardClosed = false;
        pointer.clear();
        grab.clear();
        keyboardText.clear();
    }
};

/** SteamVR's running totals for the scene app (IVRCompositor::GetCumulativeStats). */
struct SessionCounts {
    uint32_t pid = 0;            ///< the process these totals belong to
    uint64_t presents = 0;       ///< frames shown, startup and loading left out
    uint64_t reprojected = 0;
    uint64_t dropped = 0;
};

/** Render resolution per eye with SteamVR's setting and the scene app's own setting applied. */
struct RenderRes {
    double width = 0, height = 0;
    double steamvrPct = -1;  ///< SteamVR's render resolution %, -1 = Auto
    double gamePct = 100;    ///< the scene app's own setting as a % of pixels, 100 = none
};

/** The app drawing the scene (IVRApplications). */
struct SceneApp {
    uint32_t pid = 0;  ///< 0 = none (the compositor is showing)
    std::string key;   ///< GetApplicationKeyByProcessId, or "process.<comm>" for a process with no app key
    std::string name;  ///< VRApplicationProperty_Name_String, may be empty
};

/**
 * The connection to OpenVR as an overlay app.
 * Never changes SteamVR's settings (it only makes and shows overlays).
 * Images go as Vulkan images through SetOverlayTexture, not SetOverlayRaw.
 */
class VrOverlay {
public:
    /** What connect() found. */
    enum class ConnectResult {
        Ok,          ///< connected
        NotRunning,  ///< SteamVR isn't running (wait and try again)
        Error,       ///< any other failure
    };

    VrOverlay();
    ~VrOverlay();
    VrOverlay(const VrOverlay&) = delete;
    VrOverlay& operator=(const VrOverlay&) = delete;

    /**
     * Connects as an overlay app if SteamVR is running, and sets up the performance panel, Vulkan and the settings panel.
     * Checks as a background app first, so that it never starts SteamVR itself.
     * @param panelWidth the performance panel image's width (px)
     * @param panelHeight the performance panel image's height (px)
     * @param settingsWidth the settings panel image's width (px)
     * @param settingsHeight the settings panel image's height (px)
     * @param message the reason for a failure
     * @return the result
     */
    ConnectResult connect(int panelWidth, int panelHeight, int settingsWidth, int settingsHeight,
                          std::string& message);

    /**
     * For diagnostics: connects only as a background app (makes no overlay and no Vulkan, so it doesn't clash
     * with the running instance. Fails without starting SteamVR if that isn't running).
     * @param message the reason for a failure
     * @return true if connected
     */
    bool connectReadOnly(std::string& message);

    /**
     * Cleans up in a safe order: hide, take the textures off, destroy the overlays, wait a few compositor frames,
     * VR_Shutdown, then destroy the Vulkan images and device. Every API result is logged.
     */
    void shutdown();

    /**
     * Applies attachment, position, facing, width, opacity and visibility to the performance panel.
     * @param config the settings to apply
     */
    void applyConfig(const Config& config);

    /**
     * Applies the performance panel's place and look (called on its own schedule, apart from drawing).
     * On a wrist it reads the poses of controller and head, fades the panel as it turns away, and hides it at once if tracking is lost.
     * Only changes go to OpenVR, and refused ones are tried again next time. nextPlacementAt() says when to call it next.
     * @param config the settings now
     * @param now the time now (s, monotonic)
     */
    void updatePlacement(const Config& config, double now);

    /**
     * When to call updatePlacement() next. On a wrist after 1/30 s during the fade, and after 0.1 s when fully shown
     * or gone. On the head or while hidden only if something must be tried again (otherwise infinity).
     * @return the time (s, monotonic)
     */
    double nextPlacementAt() const { return nextPlacementAt_; }

    /**
     * Whether the panel is really shown: connected, and OpenVR took the last ShowOverlay. False while it's hidden by
     * the setting, by the wrist fade or lost tracking, or at alpha 0 (updatePlacement keeps checking, so it comes
     * back by itself).
     */
    bool panelShown() const { return connected_ && panelHandle_ != 0 && presentation_.shown(); }

    /**
     * Set to true for --verbose. After every applyConfig, a pollEvents shortly after
     * logs a check of the panel's facing (logFacingCheck).
     * @param verbose true to log it
     */
    void setVerbose(bool verbose) { verbose_ = verbose; }

    /**
     * Handles the waiting events. Answers SteamVR's quit (VREvent_Quit) with AcknowledgeQuit_Exiting.
     * @param includeSystem false looks only at the settings panel's events (mouse, close), for the short interval while
     *                      it is visible. true looks at SteamVR's and the performance panel's events too
     * @param result quit requests and settings panel actions. The old result is cleared, the array's capacity reused
     */
    void pollEvents(VrEvents& result, bool includeSystem = true);

    /**
     * Is the vrserver process found at connecting still alive?
     * @return true if it is (or can't be checked)
     */
    bool steamVrAlive() const;

    /**
     * Reads what tells whether the settings panel (this app's dashboard tab) is visible now (3 IPC calls).
     * @return the facts, visible() decides
     */
    SettingsVisibility settingsVisibility() const;

    /**
     * Is SteamVR's dashboard open (for --verbose)?
     * @return true if it is
     */
    bool dashboardOpen() const;

    /**
     * HMD activity level (IVRSystem::GetTrackedDeviceActivityLevel for the HMD, one IPC). Off-head reads 3
     * (k_EDeviceActivityLevel_Standby): nobody sees the panel then, so its sources pause.
     * @return the EDeviceActivityLevel value, or -1 (unknown) when not connected
     */
    int hmdActivityLevel() const;

    /** @return true if the settings panel (dashboard) was made */
    bool hasSettings() const { return dashboardHandle_ != 0; }

    /**
     * Sends the dashboard thumbnail (once, right after connecting).
     * @param rgba non-premultiplied RGBA
     * @param size the length of a side (px)
     * @return true if sent
     */
    bool submitThumbnail(const uint8_t* rgba, int size);

    /**
     * Sums up the frame times since the last call.
     * @return the figures (valid = false if there are none)
     */
    FrameStats readFrameStats();

    /**
     * Reads both controllers' batteries (every 10 seconds or so is enough).
     * @return both batteries, present = false for one that isn't connected
     */
    ControllerStatus readControllers();
    /** @return the headset battery % as SteamVR shows it, NaN if unknown */
    double hmdBatteryPct();

    /**
     * Reads the current scene app (GetCurrentSceneProcessId, then GetApplicationKeyByProcessId and the name).
     * Works in the read-only connection too.
     * @param app the result
     * @return false when not connected
     */
    bool readSceneApp(SceneApp& app) const;

    /**
     * Reads SteamVR's running frame totals for the current scene app.
     * @param counts the result
     * @return false when not connected
     */
    bool readSessionCounts(SessionCounts& counts) const;
    /** SteamVR's recommended size (its % applied) scaled by the scene app's own setting: a % of pixels
     *  ("resolutionScale", as on a PC) or a fixed size ("resolutionOverride", as on the Frame). */
    bool readRenderRes(RenderRes& res) const;

    /**
     * For diagnostics: writes the raw timing of new frames (frame index, presents, reprojection flags and so on)
     * to standard output every 0.5 s.
     * @param seconds how long to write (s)
     * @param stop the sign to stop early (SIGINT and others set it to 1)
     */
    void dumpFrameTimings(double seconds, const volatile int& stop);

    /**
     * Sends the performance panel's image. When the size differs from the current texture (the layout changed), a new texture is
     * made and the old one is kept alive for one more submit, since the compositor may still read it.
     * @param pixels width × height: cairo's premultiplied ARGB32 bytes. Kept, so the tools on the panel can be drawn
     *               over them and sent again without a new render
     * @param width texture width (px)
     * @param height texture height (px)
     * @param columns grid columns: the overlay is width_m × columns wide (width_m is one column's width)
     * @return true if sent
     */
    bool submitPanel(const uint8_t* pixels, int width, int height, int columns);

    /**
     * Sends the settings panel's image.
     * @param rgba non-premultiplied RGBA, 8 bit (the size given to connect)
     * @return true if sent
     */
    bool submitSettings(const uint8_t* rgba);

    /** The panel takes the laser only while pinned in the room with the dashboard open, so never during play. */
    void setPanelInteractive(bool interactive);
    bool panelInteractive() const { return panelInteractive_; }
    /** A tracked device's standing-space pose now. @return false if it isn't tracked */
    bool devicePose(uint32_t device, vr::HmdMatrix34_t& pose) const;
    /** @return the controller holding the dashboard's laser */
    uint32_t dashboardLaserDevice() const;
    /** Moves the pinned panel at once (while it is being dragged). */
    void setDetachedTransform(const DetachedPose& pose);
    /** Call every turn of the main loop: what the power and network pop-outs show is recorded all the time */
    void recordPopData(bool worn, double now, double dongleDbm, double homeDbm) {
        popData_.setSignals(dongleDbm, homeDbm);
        popData_.record(worn, now);
    }

    /**
     * Places the tools and pop-outs around the panel and reads taps.
     * @param worn false while nobody wears the headset: nothing is read or drawn then, only the timers go on
     * @return when to call again
     */
    double updateTouch(const Config& config, bool worn, double now);
    /** @return true once after the countdown timer reached zero */
    void setPcStreaming(bool streaming, bool noHelper, bool game) { pcStreaming_ = streaming, pcNoHelper_ = noHelper, pcGame_ = game; }
    /** The layout has the Game mic card, shown or not: a game is watched for, so the card can come back */
    void setGameMicPlaced(bool placed) { gameMicPlaced_ = placed; }
    bool gameMicIdle() const { return touchCard_.gameMicIdle(); }
    /** Where the mic cards get the level on the PC, called only while one shows */
    void setPcMicSource(std::function<PcMic(double)> source) { pcMic_ = std::move(source); }
    /** The PC's own frames for a benchmark run while streaming. @param now the clock the frames are stamped on */
    void addPcFrames(const std::vector<PcFrame>& frames, bool helperSends, double now);
    /** The long graphs' histories (TouchCard::setGraphs) */
    void setGraphs(const History* cpu, const History* gpu, const History* pcCpu, const History* pcGpu, double now,
                   const Thresholds& thresholds) {
        touchCard_.setGraphs(cpu, gpu, pcCpu, pcGpu, now, thresholds);
    }
    /** The streaming latency and bitrate histories (TouchCard::setStreamGraphs) */
    void setStreamGraphs(const History* latency, const History* mbps) { touchCard_.setStreamGraphs(latency, mbps); }
    /** The PC's top ten lists, for the pop-ups */
    void setPcTop(const PcTop& top) {
        if (top.version == pcTopVersion_) return;
        pcTopVersion_ = top.version;
        touchCard_.setPcOwnMic(top.ownMic);
        std::vector<PopRow> cpu, ram;
        for (const auto& r : top.cpu) cpu.push_back({r.first, r.second});
        for (const auto& r : top.ram) ram.push_back({r.first, r.second});
        touchCard_.setPcProcesses(std::move(cpu), std::move(ram), top.old);
    }
    /** Where the layout puts things (TouchCard::setArrangement) */
    void setArrangement(const frame_perf_overlay::GridGeometry& panel, const frame_perf_overlay::GridGeometry& tray,
                        cairo_surface_t* trayImage, unsigned trayVersion) {
        touchCard_.setArrangement(panel, tray, trayImage, trayVersion);
    }
    bool takeTimerEnded() { return std::exchange(timerEnded_, false); }

    /**
     * SteamVR's keyboard for the dashboard tab (profile names). The text comes back in VrEvents::keyboardText when
     * Done is pressed.
     * @param description shown above the keys
     * @param existing the text it starts with
     * @param maxChars longest text allowed
     * @param error why it didn't open
     * @return true if the keyboard is up
     */
    bool showKeyboard(const std::string& description, const std::string& existing, uint32_t maxChars,
                      std::string& error);

private:
    bool connected_ = false;
    uint64_t touchHandle_ = 0;        ///< the stopwatch card's overlay
    std::unique_ptr<OverlayTexture> touchTexture_;
    bool touchSent_ = false;  ///< SteamVR has been given touchTexture_
    Retired<OverlayTexture> retiredTouchTextures_;  ///< the tools' and pop-outs' earlier ones, as retiredPanelTextures_
    cairo_surface_t* touchSurface_ = nullptr;
    cairo_surface_t* panelBase_ = nullptr;   ///< the panel as last rendered, without its tools
    cairo_surface_t* panelTools_ = nullptr;  ///< the tools standing on the panel, in unscaled panel px
    cairo_surface_t* panelMix_ = nullptr;    ///< the two together: what is sent
    std::vector<uint8_t> panelRgba_;
    /** Sends the panel with its tools drawn in. @return true if sent */
    bool sendPanel();
    TouchCard touchCard_;
    bool popListShown_ = false;
    bool timerEnded_ = false;
    bool pcStreaming_ = false, pcNoHelper_ = false, pcGame_ = false;
    unsigned pcTopVersion_ = 0;
    MicControl mic_;
    MicLevels micLevels_;
    std::function<PcMic(double)> pcMic_;
    // The pop-outs above the panel, each an overlay of its own, made when it is first needed
    struct PopView {
        uint64_t handle = 0;
        std::unique_ptr<OverlayTexture> texture;
        cairo_surface_t* surface = nullptr;
        bool shown = false;
    };
    PopView popViews_[TouchCard::kPops];
    ProcessScanner popScanner_;
    /** Shows and places those the ball asks for; `show` false hides them all, open ones come back with the panel */
    void updatePops(const Config& config, bool show, double panelH, const vr::HmdMatrix34_t& panel, double now);
    PopData popData_;
    double popNextScan_ = 0;
    bool gameMicPlaced_ = false;
    /** @return true if sent */
    bool uploadSurface(OverlayTexture& texture, uint64_t handle, cairo_surface_t* surface, int w, int h);
    double buzzUntil_ = 0;     ///< both controllers buzz until then (the timer ended)
    uint32_t benchFrame_ = 0;  ///< the newest frame the benchmark has had
    void feedBenchmark();
    bool touchShown_ = false;
    uint64_t dotHandle_[2] = {0, 0};  ///< the floating touch point of each hand
    int dotState_[2] = {0, 0};        ///< 0 hidden, 1 shown
    unsigned dotColors_[2] = {~0u, ~0u};  ///< the color its picture was drawn with
    unsigned ballRgb_ = kDefaultBall;
    int ballMm_ = kBallMinMm;  ///< how far ahead of the controller
    void updateTouchDot(int hand, int state, uint32_t device, const vr::HmdMatrix34_t& devicePose,
                        const vr::HmdMatrix34_t& head);
    bool panelInteractive_ = false;   ///< the panel's input method is Mouse
    DetachedPose appliedDetached_;    ///< the room pose SteamVR was last given
    uint32_t attachedDevice_ = 0xffffffff;  ///< the device the transform was passed for (0xffffffff = vr::k_unTrackedDeviceIndexInvalid = none yet)
    bool transformDirty_ = true;            ///< the transform must be passed again (the settings changed, or it was refused)
    vr::HmdMatrix34_t panelTransform_ {};    ///< position and facing from the device, made when the settings change
    /** The transparency of the panel with its tools and pop-outs. @return false if OpenVR refused the panel's */
    bool setAlphas(double value);
    double shownAlpha_ = 0.0;               ///< what the panel has now: the setting times the tilt fade
    WristFadeState wristFade_;              ///< how much is shown on a wrist (the fade)
    PanelPresentationState presentation_;   ///< the opacity and visibility OpenVR really has
    double nextPlacementAt_ = std::numeric_limits<double>::infinity();  ///< when to call updatePlacement next
    uint32_t wristDevice_ = 0xffffffff;     ///< the index of the controller it is on (remembered, asked again now and then)
    bool wristDeviceLeft_ = true;           ///< whether wristDevice_ is the left hand's
    double wristDeviceCheckedAt_ = -1.0;    ///< when wristDevice_ was asked for (negative: not yet)
    int panelTextureHeight_ = 0;    ///< the performance panel texture's height (px, changes with the layout)
    uint64_t panelHandle_ = 0;      ///< vr::VROverlayHandle_t (performance panel)
    uint64_t dashboardHandle_ = 0;  ///< the dashboard's settings panel
    uint64_t thumbnailHandle_ = 0;  ///< the dashboard's thumbnail
    uint64_t floorRingHandle_ = 0;  ///< white ring on the floor at the playspace center (redux)
    int settingsHeight_ = 0;
    int vrserverPid_ = -1;
    uint32_t lastFrameIndex_ = 0;
    bool haveFrameIndex_ = false;   ///< the last readFrameStats got a frame
    double displayHz_ = 0.0;
    double hzCheckedAt_ = -1.0;
    bool readOnly_ = false;         ///< connected with connectReadOnly (no overlay, no Vulkan)
    bool verbose_ = false;          ///< logs a facing check after every applyConfig
    double facingCheckAt_ = 0.0;    ///< when to check the facing (0: not planned)
    Config facingCheckConfig_;      ///< the settings for the facing check (from the last applyConfig)
    std::vector<uint8_t> timingBuffer_;  ///< for the array of Compositor_FrameTiming
    std::string lastPanelError_;
    std::string lastSettingsError_;

    VulkanContext vulkan_;
    std::unique_ptr<OverlayTexture> panelTexture_;         ///< recreated when the layout changes its size
    Retired<OverlayTexture> retiredPanelTextures_;         ///< earlier sizes, freed once SteamVR is done with them
    int panelTextureWidth_ = 0;
    int panelColumns_ = 1;        ///< the overlay is width_m × this wide
    bool panelBgra_ = true;       ///< textures are B8G8R8A8 + premultiplied. FRAME_PERF_RGBA_UPLOAD=1: RGBA, converted
    double configWidthM_ = 0.20;  ///< width_m from the last applyConfig
    OverlayTexture settingsTexture_;
    OverlayTexture thumbnailTexture_;

    /**
     * Returns the index of the controller the panel is on (remembers what the role gave, and asks OpenVR again only
     * when the hand changes and once a second).
     * @param left true for the left hand
     * @param now the time now (s, monotonic)
     * @return the index (vr::k_unTrackedDeviceIndexInvalid if there is none)
     */
    uint32_t wristDeviceIndex(bool left, double now);

    /**
     * Makes the dashboard's settings panel and thumbnail. The performance panel runs even if this fails.
     * @param width the settings panel's width (px)
     * @param height the settings panel's height (px)
     */
    void createDashboard(int width, int height);
    /** Always-on white ring flat on the floor at the standing-space origin. Failure is logged and ignored. */
    void createFloorRing();

    /**
     * For diagnostics (--verbose): from the HMD's pose now, sends rays from the head's center to three points on the panel
     * (the center, 2cm along its own +x and 2cm along +y) and logs what SteamVR hit (ComputeOverlayIntersection's UV,
     * normal and distance). The normal is turned to the HMD's axes, and its dot products with the computed front R·(0,0,1)
     * and with the way to the head -pos / |pos| are logged too (close to 1: the front faces the head).
     * @param config the applied settings
     */
    void logFacingCheck(const Config& config) const;

    /**
     * Scans /proc once for vrserver's PID.
     * @return the PID, -1 if there is none
     */
    static int findVrserverPid();

    /**
     * Gets the HMD's refresh rate (asks only once every 5 seconds).
     * @param now the time now (s)
     * @return Hz, 0 if unknown
     */
    double displayHz(double now);
};
