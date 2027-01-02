// The settings panel in the SteamVR dashboard (drawing, button hit test, applying actions).
#pragma once

#include "autostart.h"
#include "config.h"
#include "layout_editor.h"  // the Layout page
#include "profiles_ui.h"    // the Profiles page
#include "update_check.h"  // vendor/frame-updater/cpp (found through CMake's include dir)

#include <cstdint>
#include <initializer_list>
#include <string>
#include <vector>

class FontSet;
struct Pen;
struct UiText;
typedef struct _cairo cairo_t;
typedef struct _cairo_surface cairo_surface_t;

/** What the settings panel's buttons stand for. */
enum class SettingsAction {
    None,
    ShowOn,
    ShowOff,
    RingOn,       ///< floor center ring on
    RingOff,      ///< floor center ring off
    AttachHead,   ///< attach to the head
    AttachLeft,   ///< attach to the left hand (its controller)
    AttachRight,  ///< attach to the right hand (its controller)
    AttachDetached,  ///< pin in the room
    BringInFront,    ///< room pin: put it in front of me (needs the headset pose: the caller does it)
    PresetLeftBottom,
    PresetCenterBottom,
    PresetRightBottom,
    PresetLeftTop,
    PresetRightTop,
    PresetWrist,  ///< puts the selected wrist's position and facing back to the default (WristPose)
    MoveLeft,     ///< to the left (head: 2cm, wrist: 1cm along the panel's own axis)
    MoveRight,    ///< to the right
    MoveUp,       ///< up
    MoveDown,     ///< down
    MoveNear,     ///< head: 5cm closer in the same direction. Wrist: 1cm out of the panel (toward the viewer)
    MoveFar,      ///< head: 5cm farther in the same direction. Wrist: 1cm the other way
    YawLeft,      ///< turn the front to the left (less yaw)
    YawRight,     ///< turn the front to the right (more yaw)
    PitchUp,      ///< turn the front up (more pitch)
    PitchDown,    ///< turn the front down (less pitch)
    RollLeft,     ///< turn left in the plane (counterclockwise seen from the front, more roll)
    RollRight,    ///< turn right in the plane (clockwise seen from the front, less roll)
    FaceMe,       ///< turns the front to the head where the panel is (roll stays, head only)
    FaceForward,  ///< back to no rotation (0, 0, 0) (head only)
    AngleStep1,   ///< the facing buttons move by 1° (only inside the settings panel)
    AngleStep5,   ///< the facing buttons move by 5° (only inside the settings panel)
    FadeOn,       ///< on a wrist: fade on tilt
    FadeOff,      ///< on a wrist: no fade on tilt
    /// the fade slider's two knobs, 5 degrees a notch from 0 to 90. A press comes in as FadeStart*, the nearer knob takes it
    FadeStart0, FadeStartLast = FadeStart0 + 18,
    FadeEnd0, FadeEndLast = FadeEnd0 + 18,
    SizeDown,
    SizeUp,
    AlphaDown,
    AlphaUp,
    ClockOff,     ///< no clock
    Clock12,      ///< 12 hour clock
    Clock24,      ///< 24 hour clock
    Reset,
    Quit,  ///< quit the app (returned only once the second press confirms it)
    AutostartOn,   ///< autostart on (systemctl --user enable)
    AutostartOff,  ///< autostart off (systemctl --user disable)
    UpdateCheckNow,     ///< the check button: checks now, ignoring the 24 hour cache (the caller handles it)
    UpdateInstall,      ///< the first press of Update: only switches to the confirmation
    UpdateConfirmYes,   ///< the confirmation's Update: starts the install (the caller handles it)
    UpdateConfirmNo,    ///< the confirmation's Cancel
    UpdateRetry,        ///< "Try again" after a failure (the caller handles it)
    UpdateDismiss,      ///< closes the "installed" / "failed" message (the caller handles it)
    // Dashboard pages
    PageLayout,      ///< show the layout editor (handled inside the panel)
    PagePlacement,   ///< show the placement cards (handled inside the panel)
    // The Profiles page. The caller does them on selectedProfileId(); Use / Reset with unsaved changes and Delete
    // only come back on the second tap
    PageProfiles,     ///< show the Profiles page (handled inside the panel)
    ProfileRow0,      ///< select row 0-7 (ProfileRow0 + i; handled inside the panel)
    ProfileRow1,
    ProfileRow2,
    ProfileRow3,
    ProfileRow4,
    ProfileRow5,
    ProfileRow6,
    ProfileRow7,
    ProfileNew,       ///< save the live layout as a new profile
    ProfileUse,       ///< load the selected profile as the live layout
    ProfileSave,      ///< overwrite the active profile with the live layout
    ProfileRename,    ///< SteamVR's keyboard for the selected profile's name
    ProfileDelete,    ///< delete the selected profile
    ProfileReset,     ///< live layout -> the built-in default (profiles untouched)
    // The Alerts page (redux): one switch per kind of alert, and Test buttons the caller plays
    PageAlerts,
    AlertLevel0, AlertLevelLast = AlertLevel0 + 34,  ///< alert sliders: row * 5 + notch (0 = 20 %)
    AlertHeadsetOn, AlertHeadsetLow, AlertHeadsetOff,
    AlertControllersOn, AlertControllersLow, AlertControllersOff,
    AlertChargerOn, AlertChargerOff,
    AlertThermalOn, AlertThermalOff,
    AlertWeakOn, AlertWeakOff,
    AlertUnstableOn, AlertUnstableOff,
    AlertCountdownOn, AlertCountdownOff,
    AlertPcHelperOn, AlertPcHelperOff,
    AlertTestHeadset, AlertTestControllers, AlertTestCharger, AlertTestThermal, AlertTestWeak, AlertTestUnstable, AlertTestCountdown,
    // The Options page (redux)
    PageOptions,
    BatteryNimh, BatteryAlkaline,
    PopoutsHover, PopoutsStay,
    ToolsClose, ToolsStay,
    BallDistance0, BallDistanceLast = BallDistance0 + 4,  ///< the touch ball's slider, 10 mm a notch
    ColorCpu, ColorGpu, ColorFrame, ColorBall,  ///< open the color box (inside the panel)
    ColorField, ColorReset, ColorDone,       ///< in the box: the caller polls takeColor()
};

/** Which page the dashboard tab shows. */
enum class SettingsPage { Layout, Placement, Profiles, Alerts, Options };

/**
 * Applies an action to the settings (Quit and None do nothing). Position and facing buttons change the current attachment's values.
 * @param action the action
 * @param config the settings to change
 * @param angleStepDeg the facing buttons' step (degrees, 1 or 5). They move to that step's marks
 * @return true if the settings changed
 */
bool applySettingsAction(SettingsAction action, Config& config, double angleStepDeg = 1.0);

/**
 * Draws the settings panel's image and finds the button under the laser pointer.
 */
class SettingsPanel {
    friend struct SettingsPanelTestAccess;  // tests read the button labels
public:
    /** How long "Quit app" waits for the second, confirming press (s). */
    static constexpr double kQuitConfirmSec = 3.0;

    /**
     * @param fonts the fonts to use (must outlive this object)
     */
    explicit SettingsPanel(const FontSet& fonts);
    ~SettingsPanel();
    SettingsPanel(const SettingsPanel&) = delete;
    SettingsPanel& operator=(const SettingsPanel&) = delete;

    /**
     * Draws the panel from the settings and the hovered and pressed buttons.
     * @param config the settings now
     * @param autostart the state of autostart now
     * @param update the state of the update check and install now
     */
    void render(const Config& config, const AutostartStatus& autostart, const frame_updater::UpdateStatus& update,
                const ProfilesUiState& profiles = ProfilesUiState());

    /**
     * Hands the editor the current layout. Call before each batch of pointer events, so a press works on the
     * layout the user sees (a file reload may have changed it since the last draw).
     * @return true if it differed from what the tab shows (redraw it)
     */
    bool syncLayout(const frame_perf_overlay::Layout& layout) { return editor_.sync(layout); }

    /**
     * The pointer moved.
     * @param x px from the left edge
     * @param y px from the top edge
     * @return true if the hovered button changed (needs a redraw)
     */
    bool pointerMove(double x, double y);
    /** @return the level reached by dragging a slider knob since the last call (None: nothing) */
    SettingsAction takeDrag() { const SettingsAction a = drag_; drag_ = SettingsAction::None; return a; }

    /**
     * Smooth scroll on the tab (VREvent_ScrollSmooth), over the editor's lanes.
     * @param dy the event's ydelta
     * @return true if a redraw is needed
     */
    bool scroll(double dy);

    /** Takes the editor's queued edit (base version + edited layout). @return false if none */
    bool takeLayoutCommit(uint32_t& baseVersion, frame_perf_overlay::Layout& layout) {
        return editor_.takeCommit(baseVersion, layout);
    }

    /** How the edit taken last went (shown in the editor). */
    void layoutCommitResult(LayoutEditor::CommitOutcome outcome) { editor_.commitResult(outcome); }

    /** @return true while the editor holds a press or a drag (poll the pointer at the fast rate) */
    bool editorBusy() const { return editor_.busy(); }

    /**
     * The color picked in the color box since the last call.
     * @param which 0 CPU, 1 GPU, 2 Frame
     * @param rgb 0xRRGGBB
     * @return false if there is none
     */
    bool takeColor(int& which, unsigned& rgb);
    /** @return true while the pointer holds a button, a slider or the color box (the caller saves when it lets go) */
    bool holding() const { return pressed_ != SettingsAction::None; }
    /** Opens the color box (--dump-settings-png, tests) */
    void openColorBox(int which) { colorBox_ = which; colorPlaced_ = false; }

    /** Switches the page (tests, --dump-settings-png). */
    void showPage(SettingsPage page) { page_ = page; }
    /** @return the page shown */
    SettingsPage page() const { return page_; }

    /** @return the profile selected on the Profiles page ("" = none) */
    const std::string& selectedProfileId() const { return selectedProfile_; }
    /** Selects a profile (tests, --dump-settings-png) */
    void selectProfile(const std::string& id) { selectedProfile_ = id; }

    /**
     * Whether the live layout has unsaved changes right now. Call before each pointerDown: Use / Reset ask for a
     * second tap on this, not on the state the page was last drawn with (a file reload may have come in since).
     */
    void setProfilesUnsaved(bool unsaved) { lastProfiles_.unsaved = unsaved; }

    /** The centre of a button as last laid out. @return false if it isn't on the tab */
    bool buttonCenter(SettingsAction action, double& x, double& y) const {
        const Button* b = findButton(action);
        if (b == nullptr) return false;
        x = b->x + b->w / 2;
        y = b->y + b->h / 2;
        return true;
    }

    /** @return the editor (tests) */
    const LayoutEditor& editor() const { return editor_; }

    /**
     * A button was pressed. "Quit app" first asks for confirmation, and a second press within kQuitConfirmSec returns Quit.
     * @param x px from the left edge
     * @param y px from the top edge
     * @param now the time now (s, monotonic)
     * @return the pressed button's action (None outside the buttons and for the first Quit press)
     */
    SettingsAction pointerDown(double x, double y, double now);

    /**
     * The button was released. Also ends an editor drag (a drop may queue an edit: takeLayoutCommit).
     * @param x px from the left edge
     * @param y px from the top edge
     * @return true if a pressed look was cleared (needs a redraw)
     */
    bool pointerUp(double x, double y);

    /**
     * The pointer left the panel.
     * @return true if it needs a redraw
     */
    bool pointerLeave();

    /**
     * Moves on what changes with time (the quit confirmation running out).
     * @param now the time now (s, monotonic)
     * @return true if it needs a redraw
     */
    bool tick(double now);

    /**
     * Returns the drawn image as non-premultiplied RGBA for OpenVR.
     * @return width() * height() * 4 bytes
     */
    const std::vector<uint8_t>& toRgba();

    /**
     * Saves the drawn image as a PNG.
     * @param path where to save it
     * @return true if saved
     */
    bool writePng(const std::string& path) const;

    /**
     * Shows the "press again to quit" state, to check its look (for --dump-settings-png).
     */
    void armQuitForPreview();

    /**
     * Shows the update confirmation ("Update to %s?"), to check its look (for --dump-settings-png).
     */
    void armUpdateConfirmForPreview();

    /** @return the image's width (px) */
    int width() const;
    /** @return the image's height (px) */
    int height() const;

    /**
     * The facing buttons' step now. Not saved in the settings file, it starts at 1° every time.
     * @return the step (degrees, 1 or 5)
     */
    double angleStepDeg() const { return angleStepDeg_; }

private:
    /** One button. Its text is looked up when it is drawn. */
    struct Button {
        SettingsAction action;
        double x, y, w, h;
    };

    const FontSet& fonts_;
    cairo_surface_t* surface_ = nullptr;
    cairo_t* cr_ = nullptr;
    std::vector<uint8_t> rgba_;
    std::vector<Button> buttons_;
    /** Which set of card buttons is laid out (was wristLayout_, a bool). */
    enum class ButtonMode { Layout, Head, Wrist, Room, Profiles, Alerts, Options };
    ButtonMode mode_ = ButtonMode::Head;  ///< where the buttons are now (render() places them again when the attachment or page changed)
    SettingsPage page_ = SettingsPage::Placement;  ///< The tab opens on Placement, the first page
    LayoutEditor editor_;                       ///< the Layout page
    SettingsAction hover_ = SettingsAction::None;
    bool autostartInstalled_ = true;  ///< whether the unit was there at the last draw (without it the autostart buttons can't be pressed)
    SettingsAction drag_ = SettingsAction::None;
    int fadeStartNotch_ = 9, fadeEndNotch_ = 15;  ///< the fade knobs as last drawn or dragged
    // The color box over the Options page
    int colorBox_ = -1;                    ///< 0 CPU, 1 GPU, 2 Frame, 3 touch ball, -1 closed
    bool colorPlaced_ = false;             ///< the ring is where the pointer put it, not worked out from the color
    double colorX_ = 0, colorY_ = 0;       ///< the ring, in the field
    bool colorPicked_ = false;             ///< pickedRgb_ waits for takeColor()
    unsigned pickedRgb_ = 0;
    cairo_surface_t* colorField_ = nullptr;  ///< every color, drawn once
    void pickColor(double x, double y);
    void drawColorBox(const Pen& pen, const UiText& text, const Config& config);
    SettingsAction pressed_ = SettingsAction::None;
    bool quitArmed_ = false;
    double quitArmedUntil_ = 0.0;
    bool updateConfirmArmed_ = false;  ///< Update was pressed once and the confirmation is showing
    // The Profiles page
    std::string selectedProfile_;                    ///< "" = none
    std::vector<std::string> profileRowIds_;         ///< the ids of the rows as last drawn
    ProfilesUiState lastProfiles_;                   ///< as last drawn (the two-tap rule needs `unsaved`)
    SettingsAction profileArmed_ = SettingsAction::None;  ///< Use / Reset / Delete waiting for the second tap
    double profileArmedUntil_ = 0.0;
    std::vector<SettingsAction> profileDisabled_;    ///< Profiles page buttons drawn disabled (not hittable)
    double angleStepDeg_ = 1.0;        ///< the facing buttons' step (degrees), switched by "By 1° / By 5°" (remembered only while running)

    /**
     * Places the three cards' buttons (at start, and when the attachment changes between head and wrist. The bottom row and
     * the update bar are placed in every render()). On a wrist the only position button is "Default wrist position", and the
     * facing card's last rows change from "Face me / Face forward" to fade on tilt and the fade slider.
     */
    void layoutButtons();

    /**
     * Finds the button at a point.
     * @param x px from the left edge
     * @param y px from the top edge
     * @return the button's action, None if there is none
     */
    SettingsAction hitTest(double x, double y) const;

    /**
     * Looks up a button's text.
     * @param action the button's action
     * @param text the texts
     * @return the text
     */
    std::string labelOf(SettingsAction action, const UiText& text) const;

    /**
     * Finds a button by its action.
     * @param action the action
     * @return the button, nullptr if there is none
     */
    const Button* findButton(SettingsAction action) const;

    /**
     * Places a button of the bottom row or the update bar (their width depends on text and state, so every draw places them again).
     * A button that exists is only moved, otherwise it is added.
     * @param action the action
     * @param x left
     * @param y top
     * @param w width
     * @param h height
     */
    void placeFooterButton(SettingsAction action, double x, double y, double w, double h);

    /**
     * Draws a switch (a rounded pill whose selected part has accent fill + check mark). For two choices or more.
     * @param pen the drawing tools
     * @param text the texts
     * @param actions the actions from the left (their buttons must be placed)
     * @param selected the selected one (from 0, -1 = none)
     * @param usable whether it can be pressed (if not: no outline, faint text)
     */
    void drawSegmented(const Pen& pen, const UiText& text, std::initializer_list<SettingsAction> actions, int selected,
                       bool usable) const;

    /**
     * Draws one button (position, nudge, - / +, reset).
     * @param pen the drawing tools
     * @param text the texts
     * @param action the action
     * @param selected if selected (position buttons), accent fill + check mark
     * @param size the text size (made smaller if it doesn't fit)
     * @param rotateIcon the rotate icon (-1 = ⟲ counterclockwise left of the text, +1 = ⟳ clockwise right of it, 0 = none).
     *                   The font has no ⟲ ⟳, so they are drawn with lines
     * @param check whether selected adds a check mark (false: an accented button with fill only, the update bar's Update)
     */
    void drawButton(const Pen& pen, const UiText& text, SettingsAction action, bool selected, double size,
                    int rotateIcon = 0, bool check = true) const;

    /**
     * Draws the title and the status pill at the top right (● Panel shown / ○ Panel hidden).
     * @param pen the drawing tools
     * @param text the texts
     * @param config the settings now
     * @return the x of the pill's left edge (the update bar goes left of it)
     */
    double drawHeader(const Pen& pen, const UiText& text, const Config& config) const;

    /**
     * The page switch (Layout | Placement) next to the title. Places its buttons, so not const.
     * @return its right edge
     */
    double drawPageSwitch(const Pen& pen, const UiText& text, double left);

    /** The Profiles page: the list (left) and the selected profile's actions (right). Places its buttons. */
    void drawProfilesPage(const Pen& pen, const UiText& text, const ProfilesUiState& profiles);
    /** The Alerts page (redux): one row per voice alert with On / Off and Test. Places its buttons. */
    void drawAlertsPage(const Pen& pen, const UiText& text, const Config& config);

    /** The Options page (redux): controller batteries, center marker, autostart, pop-outs, side panel, colors and ball. Places its buttons. */
    /** The fade slider: where the panel begins to fade and where it is gone. Dimmed while the fade is off. */
    void drawFadeSlider(const Pen& pen, const UiText& text, const Config& config) const;
    void drawNotches(const Pen& pen, SettingsAction first, int at, const char* low, const char* high, double trackX,
                     double notch, double y, double h, bool on);
    void drawOptionsPage(const Pen& pen, const UiText& text, const Config& config, const AutostartStatus& autostart);
    /** A Profiles page button; a disabled one is drawn faded and isn't hittable */
    void drawProfileButton(const Pen& pen, const UiText& text, SettingsAction action, double x, double y, double w,
                           bool enabled, bool primary);

    /**
     * Draws the left card, "Panel" (show, size, opacity, clock, reset).
     * @param pen the drawing tools
     * @param text the texts
     * @param config the settings now
     */
    void drawPanelCard(const Pen& pen, const UiText& text, const Config& config) const;

    /**
     * Draws the middle card, "Position" (attachment, position buttons, nudge cross, Closer / Farther, the position now).
     * The head has 5 position buttons (upper left and right, lower left, center and right), a wrist only "Default wrist position".
     * @param pen the drawing tools
     * @param text the texts
     * @param config the settings now
     */
    void drawPositionCard(const Pen& pen, const UiText& text, const Config& config) const;

    /**
     * Draws the right card, "Facing" (rotate, up and down, left and right, the 1° / 5° step, the facing now). The last rows are
     * "Face me / Face forward" for the head, and fade on tilt with the fade slider for a wrist.
     * @param pen the drawing tools
     * @param text the texts
     * @param config the settings now
     */
    void drawFacingCard(const Pen& pen, const UiText& text, const Config& config) const;

    /**
     * Draws the bottom row (quit) and the one-line note.
     * @param pen the drawing tools
     * @param text the texts
     * @param config the settings now
     * @param autostart the state of autostart now
     */
    void drawFooter(const Pen& pen, const UiText& text, const Config& config, const AutostartStatus& autostart);

    /**
     * The update check and install bar between the title and the status pill (always one line + buttons on the right).
     * @param pen the drawing tools
     * @param text the texts
     * @param config the settings now
     * @param update the state of the update check and install now
     * @param left the x of the bar's left edge
     * @param right the x of the bar's right edge
     */
    void drawUpdateBar(const Pen& pen, const UiText& text, const frame_updater::UpdateStatus& update,
                       double left, double right);
};

/**
 * Draws the thumbnail (icon) for the row below the dashboard (the word "Perf" and a graph).
 * @param fonts the fonts to use
 * @param size the length of a side (px)
 * @param rgba where the non-premultiplied RGBA goes
 * @param pngPath also saved as a PNG here, unless empty
 */
void renderThumbnail(const FontSet& fonts, int size, std::vector<uint8_t>& rgba, const std::string& pngPath = "");
