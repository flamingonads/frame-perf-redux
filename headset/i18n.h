// The texts on screen. Drawing code takes them from here and has none of its own.
// Log and --print output isn't in here. The performance panel's widget texts are in core/render/widget_text.
#pragma once

#include "widget_text.h"  // the widgets' strings (core/render)

#include <string>

/**
 * All texts of the panel and the settings panel.
 */
struct UiText {
    // ---- Settings panel ----
    const char* settingsTitle;
    const char* cardPanel;              ///< the left card's heading (panel)
    const char* sentenceBreak;          ///< what joins two sentences in the bottom line
    const char* panelShown;
    const char* panelHidden;
    const char* rowShow;
    const char* rowPosition;
    const char* rowNudge;
    const char* rowSize;
    const char* rowOpacity;
    const char* rowAutostart;           ///< autostart
    const char* rowFloorRing;           ///< floor center ring
    const char* autostartNextLaunch;    ///< from the next SteamVR start
    const char* autostartNotInstalled;  ///< not installed
    const char* autostartBusy;          ///< switching
    const char* autostartFailed;        ///< switching failed
    const char* on;
    const char* off;
    const char* bottomLeft;
    const char* bottomCenter;
    const char* bottomRight;
    const char* topLeft;
    const char* topRight;
    const char* moveLeft;
    const char* moveRight;
    const char* moveUp;
    const char* moveDown;
    const char* nearer;
    const char* farther;
    const char* reset;
    const char* quit;           ///< quit the app
    const char* quitConfirm;    ///< press again to quit
    const char* positionNow;    ///< the position now (sideways, height and distance follow)
    const char* posX;
    const char* posY;
    const char* posZ;
    const char* cardFacing;     ///< the facing card's heading
    const char* yawLeft;        ///< turn the front to the left
    const char* yawRight;       ///< turn the front to the right
    const char* pitchUp;        ///< turn the front up
    const char* pitchDown;      ///< turn the front down
    const char* rollLeft;       ///< turn left in the plane (counterclockwise)
    const char* rollRight;      ///< turn right in the plane (clockwise)
    const char* faceMe;         ///< face me
    const char* faceForward;    ///< face forward (no rotation)
    const char* angleStep1;     ///< the facing buttons move by 1 degree
    const char* angleStep5;     ///< the facing buttons move by 5 degrees
    const char* facingNow;      ///< the facing now (yaw, pitch and roll follow)
    const char* yawName;
    const char* pitchName;
    const char* rollName;
    const char* footer;         ///< says that changes apply at once
    // ---- Updates (from vendor/frame-updater/strings.md) ----
    const char* rowUpdateCheck;          ///< explains the setting ("check for new versions")
    const char* updateUpToDateFormat;    ///< `UpToDate` (%s is the version)
    const char* updateChecking;          ///< `checking`, with no answer yet
    const char* updateAvailableFormat;   ///< `Available` (%s is the version)
    const char* updateButton;            ///< press Update (goes on to the confirmation)
    const char* updateManual;            ///< what to do when `installable` is false
    const char* updateReleasePage;       ///< before the release page's address
    const char* updateConfirmFormat;     ///< the confirmation's question (%s is the version)
    const char* updateConfirmHint;       ///< a note for the confirmation
    const char* updateConfirmYes;        ///< the confirmation's go button
    const char* updateConfirmNo;         ///< the confirmation's cancel button
    const char* updateInstallingFormat;  ///< `Installing` (%s is the step's text, below)
    const char* updateInstalledFormat;   ///< `Installed` (%s is the version)
    const char* updateInstallFailed;     ///< `InstallFailed` heading (the reason follows)
    const char* updateCheckFailed;       ///< `CheckFailed` heading (the reason follows)
    const char* updateCheckNow;          ///< the check button (as in strings.md, it fits)
    const char* updateRetry;             ///< `InstallFailed`: the retry button
    const char* updateDismiss;           ///< closes `Installed` / `InstallFailed`
    const char* updateLogHint;           ///< a note after a failure (where the log is)
    // ---- Attachment, wrist, clock ----
    const char* rowAttachment;    ///< the position card's "Attach to"
    const char* attachHead;       ///< attach to: head
    const char* attachLeft;       ///< attach to: left hand (its controller)
    const char* attachRight;      ///< attach to: right hand (its controller)
    const char* attachRoom;       ///< pinned in the room
    const char* bringInFront;
    const char* detachedHint;     ///< how to drag it
    const char* notPlaced;
    const char* wristPreset;      ///< the position button on a wrist (back to the default wrist position and facing)
    const char* wristOffsetFormat;  ///< the position now, on a wrist (%.0f is the distance from the default, cm)
    const char* rowWristFade;     ///< fade on tilt
    const char* fadeStartFormat;  ///< over the fade slider, left (%.0f: degrees)
    const char* fadeEndFormat;    ///< over the fade slider, right
    const char* rowClock;         ///< clock
    const char* clock12;          ///< the 12 hour button
    const char* clock24;          ///< the 24 hour button
    const char* clockLabel;       ///< the performance panel's clock heading
    // ---- Dashboard pages and the layout editor ----
    const char* pageLayout;          ///< page switch: the layout editor
    const char* pagePlacement;       ///< page switch: attach point, position, size, ...
    const char* editorTitle;         ///< layout card title
    const char* editorHint;          ///< layout card hint
    const char* editorNewColumn;     ///< the empty lane on the right
    const char* editorDropToRemove;  ///< palette card while a widget is dragged over it
    const char* paletteTitle;        ///< palette card title
    const char* paletteTools;        ///< heading over the tool chips
    const char* sideAlwaysVisible;   ///< heading over the main panel's columns
    const char* sideHidden;          ///< heading over the side panel's column
    const char* paletteNetwork;      ///< palette chip for Network (the card's title names the link)
    const char* selectedNone;        ///< no widget selected
    const char* noSettings;          ///< the selected widget has no settings
    const char* removeWidget;        ///< remove the selected widget
    const char* layoutSaved;         ///< status after an applied edit
    const char* layoutStale;         ///< status after a rejected (stale) edit
    const char* layoutSaveFailed;    ///< status after a failed save
    const char* rowCompact;          ///< the short card (off adds the extra rows)
    // ---- The Profiles page ----
    const char* pageProfiles;        ///< page switch
    const char* cardProfiles;        ///< the list's title
    const char* profileCountFormat;  ///< "%zu / %zu" profiles used
    const char* profileNone;         ///< no profiles yet
    const char* profileActive;       ///< chip on the active profile
    const char* profileUnsaved;      ///< chip: the live layout differs from it
    const char* profileUse;
    const char* profileSave;         ///< overwrite the active profile
    const char* profileRename;
    const char* profileDelete;
    const char* profileNew;
    const char* profileReset;        ///< live layout -> the built-in default
    const char* profileTapAgain;     ///< Use / Reset armed: the live layout's changes would be lost
    const char* profileDeleteAgain;  ///< Delete armed
    const char* profileNotSaved;     ///< no active profile and the live layout isn't saved in any
    const char* profileHint;         ///< what a profile holds
    const char* profileKeyboard;     ///< the keyboard's description when renaming
    // ---- The layout editor's settings for the process lists ----
    const char* rowItems;            ///< CPU / RAM items: rows shown
    const char* rowSumSameName;      ///< one row per process name
    const char* rowHideSystem;       ///< leave out SteamOS / Steam / SteamVR (hide_rules.json)
    // ---- The Alerts page (redux) ----
    const char* pageAlerts;
    const char* cardAlerts;
    const char* alertsHint;
    const char* alertHeadset;
    const char* alertHeadsetDesc;
    const char* alertControllers;
    const char* alertControllersDesc;
    const char* alertCharger;
    const char* alertChargerDesc;
    const char* alertThermal;
    const char* alertThermalDesc;
    const char* alertWeak;
    const char* alertWeakDesc;
    const char* alertUnstable;
    const char* alertUnstableDesc;
    const char* alertCountdown;
    const char* alertCountdownDesc;
    const char* alertPcHelper;
    const char* alertPcHelperDesc;
    const char* alertTest;
    // ---- The Options page (redux) ----
    const char* pageOptions;
    const char* cardOptions;
    const char* rowControllerBattery;
    const char* controllerBatteryDesc;  ///< lines split at '\n'
    const char* batteryAlkaline;
    const char* floorRingDesc;
    const char* autostartDesc;
    const char* alertControllersNimhDesc;
    const char* low;  ///< the battery alerts' third position: only the later warnings
    const char* alertHeadsetLowDesc;
    const char* alertControllersLowDesc;
    const char* alertControllersNimhLowDesc;
    const char* rowPopouts;
    const char* popoutsHover;
    const char* popoutsStay;
    const char* popoutsDesc;
    const char* rowTools;
    const char* toolsClose;
    const char* toolsStay;
    const char* toolsDesc;
    const char* rowColors;
    const char* colorsDesc;
    const char* colorTitle[4];  ///< over the color box: CPU, GPU, Frame, touch ball
    const char* colorPreview;
    const char* colorReset;
    const char* colorDone;
    const char* rowBallDistance;
    const char* ballDistanceDesc;
};

/**
 * Returns the texts.
 * @return the texts (valid until the program ends)
 */
const UiText& uiText();

/**
 * Puts an update step (`UpdateStatus::step`) into words. An unknown step is returned as it is.
 * @param step "start" / "download" / "verify" / "extract" / "install"
 * @return the text
 */
std::string updateStepText(const std::string& step);

/**
 * Puts an update error code (`UpdateStatus::error`) into words. An unknown code gets the text of "other".
 * @param error the error code of frame-update.sh / update_check.h
 * @return the text
 */
std::string updateErrorText(const std::string& error);

/**
 * The result of an action on the Profiles page, in words.
 * @param what "saved-as" / "new-failed" / "using" / "use-failed" / "saved-to" / "save-failed" / "keyboard-failed" /
 *             "deleted" / "delete-failed" / "reset" / "reset-failed" / "renamed" / "rename-failed" / "gone"
 * @param name the profile's name (some texts don't use it)
 * @param error the reason (only for a failure)
 * @return the text
 * @example
 * profileStatusText("saved-to", "Racing", "") // "Saved to Racing"
 */
std::string profileStatusText(const std::string& what, const std::string& name,
                              const std::string& error);
