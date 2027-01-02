// The tools (mics, countdown, benchmark, stopwatch), pressed by tapping them with a point ahead of a controller,
// and the hidden tray that pops out beside the panel. A tool sits wherever the layout puts it: on the panel or in
// the tray. With the tray closed there is a small arrow button on each side of the panel's foot.
// No buttons or trigger are read, so the running game gets no input from it. Pure logic and drawing.
#pragma once

#include "render/draw.h"
#include "pop_data.h"
#include "render/grid_renderer.h"
#include "touch_bench.h"

#include <string>
#include <vector>

// The picture: the panel's place in the middle, an arrow each side of it and room for the hidden tray beyond each
// arrow. Its bottom lines up with the panel's. It grows with the panel's columns and with what the tray holds
constexpr int kTouchPanelPx = 512;                                     ///< one column of the panel
constexpr int kTouchPanelX = 584;                                      ///< left edge of the panel's place
constexpr int kTouchTrayPx = 512;                                      ///< the tools' tray
constexpr double kTouchBubbleM = 0.15;   ///< the ball appears this close to the panel or tools, from any side
constexpr double kTouchRearmM = 0.01;    ///< pull back this far before the next press
constexpr double kTouchBehindM = 0.05;   ///< deeper than this behind is not a press
constexpr double kTouchBallM = 0.0056;   ///< radius of the ball: a press is its surface touching a button

// The pop-up over the panel while the ball is on the Frame box: what is using the headset's CPU and memory
constexpr int kTouchPopRows = 10;
constexpr int kTouchPopW = 512, kTouchPopH = 295;
constexpr double kTouchHoverM = 0.01;    ///< this close in front of a card shows its pop-out
constexpr double kTouchDwellSec = 0.15;  ///< "stay open": the ball rests this long before a pop-out opens, so that one passing by doesn't
constexpr double kTouchHoverKeepM = 0.005;  ///< further it may drift before the pop-out goes, so it doesn't flicker
constexpr double kTouchFrameBoxH = 143;  ///< the Frame box's height on the panel

// The large pop-outs above the panel: power with the ball on the Power card, the network with it on the upload and download tile
constexpr int kTouchBelowW = 512, kTouchPowerH = 514, kTouchNetH = 149;

struct BelowData {
    const History *used = nullptr, *in = nullptr, *down = nullptr, *up = nullptr;
    const History* signal[2] = {nullptr, nullptr};  ///< dBm: the dongle, home Wi-Fi
    PowerNow power;
    Usage usage;
    double now = 0;
    unsigned version = 0;  ///< changes when any of it does
};

struct PopRow {
    std::string name;
    double value = 0;  ///< % of one core, or MiB
};

struct MicState {
    bool known = false, allMuted = false, game = false, gameMuted = false;
    int allVolume = 0, gameVolume = 0;  ///< percent
    // Sound out: the device in use, and how many there are to switch between
    bool outKnown = false, outMuted = false;
    int outVolume = 0, outCount = 0;
    std::string outName;
    std::string inName;  ///< the default microphone
    // The headset's feed to a streaming PC: muting it blocks everything on the PC and nothing on the headset
    bool feed = false, feedMuted = false;
    int feedVolume = 0;
    // For the voice bars, from the last reading only and never from a press that is still on its way: whether
    // the game's own recording runs, and how much of the sound its mute and level let through (0 to 1, amplitude)
    bool gameHears = false;
    double gameGets = 0;
};

struct MicCommand {
    bool game = false, mute = false;
    int value = 0;  ///< mute: 0 or 1. Otherwise the level in percent
    bool out = false, next = false;  ///< the sound out instead of a mic; go to the next device
    bool feed = false;  ///< the feed to the PC, not the game
};

class TouchCard {
public:
    enum Side { Closed = -1, Left = 0, Right = 1 };
    enum Button {
        None = -1, ArrowLeft, ArrowRight,
        Add10m, Add1m, Add10s, TmStart, TmReset, BenchStart, BenchReset, SwStart, SwReset, MicAll, MicGame, OutDevice, OutMute, kButtons
    };
    struct Rect {
        double x, y, w, h;
    };
    TouchCard();
    /**
     * Where the layout puts things, as drawn: the panel, and the hidden column with its picture.
     * @param tray the hidden column's picture (nullptr: blank cards), owned by the caller
     * @param trayVersion changes when that picture does
     */
    void setArrangement(const frame_perf_overlay::GridGeometry& panel, const frame_perf_overlay::GridGeometry& tray,
                        cairo_surface_t* trayImage, unsigned trayVersion);
    int width() const { return 1680 - kTouchPanelPx + panelW_; }  ///< the picture's size
    int height() const;
    int panelHeight() const { return panelH_; }
    bool micShown() const;  ///< a mic or volume card is on screen
    /** The microphone's level is needed: a mic card is on screen */
    bool micLevelsShown() const { return card(0, open_).w > 0 || card(1, open_).w > 0; }
    /** The same for the level on the streaming PC */
    bool pcMicLevelsShown() const { return card(1, open_).w > 0 && !pcOwnMic_; }
    /** The second mic card has nothing to control: no game records, or while streaming the PC uses its own microphone.
     *  A missing feed does not count, as the card being there is what makes the PC helper open it */
    bool gameMicIdle() const { return pc_ ? pcOwnMic_ : !(mic_.known && mic_.game); }
    /** Where a button is (no size if it isn't on screen). Those in the tray move with the side it is open on */
    Rect rect(Button button, Side side) const;

    /**
     * One hand's ball in picture pixels and metres in front of the picture (negative = behind).
     * @param panelWidthM how wide the panel is
     * @param panelTopV the panel's top edge in picture pixels (negative: it reaches above the picture)
     * @return true if this pressed a button
     */
    bool update(int hand, bool tracked, double u, double v, double z, double panelWidthM, double now, double panelTopV = 0.0);
    /** Time passing: the timer reaching zero and the benchmark reaching its end. @return true when the timer ends */
    bool tick(double now);
    void close() { open_ = Closed; }  ///< back to the smallest state
    /**
     * Where the benchmark's figures come from, and the frame time the display allows
     * @param noHelper the PC streams, but its helper is not there to send numbers
     */
    void setSource(bool pcStreaming, double hz, bool noHelper = false, bool game = true);
    /** The PC helper sends its frames, so the benchmark can run while streaming */
    void setPcFrames(bool available) { pcFrames_ = available; }
    /** The run under way, or the one shown, is the PC's */
    bool benchOnPc() const { return bench_.state() == Benchmark::State::Idle ? pc_ : benchPc_; }
    /** The Frame box's top edge on the panel, in picture pixels (< 0: not drawn yet) */
    /** What the ball is asking for: the process lists, or the long graphs of this device or the PC */
    enum Pop { NoPop, PopList, PopGraphs, PopPcGraphs, PopPower, PopNet, PopPcList, PopMemory, PopStream, PopSignal };
    static constexpr int kPops = PopSignal + 1;
    void setBelow(const BelowData& data) { below_ = data; }
    Pop pop() const { return static_cast<Pop>(hands_[0].hover ? hands_[0].hover : hands_[1].hover); }
    bool hovering() const { return pop() != NoPop; }
    /** Pop-outs stay until their spot is tapped, several at a time, instead of going when the ball leaves */
    void setStayOpen(bool stay) {
        if (stay != stay_) stayed_.clear();
        stay_ = stay;
    }
    /** The pop-outs to show, the oldest first */
    std::vector<Pop> pops() const;
    int popHeight(Pop pop) const;          ///< of its card or cards, in px
    static int popMaxHeight(Pop pop);      ///< the tallest it gets: its picture's height, the cards at the foot
    /** Draws a pop-out into a kTouchPopW x popMaxHeight() surface if anything changed. @return true if redrawn */
    bool drawPop(Pop pop, cairo_surface_t* surface);
    /** The Overview's histories for the graphs that pop out, and the clock they were recorded on */
    void setGraphs(const History* cpu, const History* gpu, const History* pcCpu, const History* pcGpu, double now,
                   const Thresholds& thresholds = Thresholds());
    void setProcesses(std::vector<PopRow> cpu, std::vector<PopRow> ram, bool cpuValid);
    /** @param old the PC's numbers stopped since: shown in gray */
    void setPcProcesses(std::vector<PopRow> cpu, std::vector<PopRow> ram, bool old = false);
    void setStreamGraphs(const History* latency, const History* mbps) { latency_ = latency, mbps_ = mbps; }
    /** A slider's track: 0 the whole headset's mic, 1 the game's, 2 the volume */
    Rect slider(int which, Side side) const;
    void setMic(const MicState& mic, double now);
    /** Windows on the streaming PC records from its own microphone: the PC mic card is off */
    void setPcOwnMic(bool own) {
        if (own != pcOwnMic_) pcOwnMic_ = own, ++micChanges_;
    }
    /**
     * The microphone's new peaks, one per 50 ms.
     * @param frame what apps on the headset hear
     * @param pc what arrives on the streaming PC
     */
    void addMicLevels(const std::vector<float>& frame, const std::vector<float>& pc, double now);
    /** The last peaks: 0 the headset, 1 the game or the PC. The newest last; -1 muted and silent */
    const std::vector<float>& micWave(int which) const { return waves_[which]; }
    static constexpr size_t kWaveBins = 95;  ///< a little under five seconds
    /** How strongly a mic card's voice bars show, 0 to 1: 0 the headset, 1 the game or the PC */
    double voice(int which) const;
    /** The next change asked for by a tap or a slide. @return false when there is none */
    bool takeMicCommand(MicCommand& command);
    bool near() const { return hands_[0].near || hands_[1].near; }
    bool near(int hand) const { return hands_[hand].near; }
    bool anythingRunning() const { return swRunning_ || tmRunning_ || bench_.state() == Benchmark::State::Running; }
    Side open() const { return open_; }
    double stopwatch(double now) const { return swTotal_ + (swRunning_ ? now - swStartedAt_ : 0.0); }
    double timer(double now) const;  ///< seconds left
    bool timerRunning() const { return tmRunning_; }
    Benchmark& bench() { return bench_; }
    void redraw() { drawn_ = beside_ = -1; }  ///< the next draw paints even if nothing changed
    void loadFonts(const std::string& regular, const std::string& bold) { fonts_.load(regular, bold); }
    /** Draws into a width() x height() ARGB32 surface if anything changed. @return true if redrawn */
    bool draw(cairo_surface_t* surface, double now);
    /**
     * Moves what draw() painted on the panel's place out of the picture and into one of the panel's size, made anew
     * when that changes. The panel's own picture then carries it: two overlays in one plane flicker against each other.
     */
    void takePanelPart(cairo_surface_t* picture, cairo_surface_t*& part) const;
    /** @return true if the last draw() may have changed something beside the panel (the arrows, the open tray) */
    bool besideChanged() const { return besideChanged_; }

private:
    struct Hand {
        bool near = false, armed = false;
        int hover = NoPop;
        double hoverSince = 0;
        bool acted = false;  ///< this visit already opened or closed its pop-out
        int slide = -1;  ///< the mic slider being dragged
    };
    Button buttonAt(double u, double v) const;
    void press(Button button, double now);
    void drawTools(const Pen& pen, double now);
    void drawVolume(const Pen& pen);
    bool flashing_ = false;
    struct Place {  ///< one tool's card, from the panel's or the tray's top left
        bool there = false, inTray = false;
        double x = 0, y = 0, w = 0, h = 0;
    };
    static constexpr int kTools = 6;
    /** @return the card's place in the picture, or no size if it isn't on screen */
    Rect card(int tool, Side side) const;
    Place places_[kTools];
    int panelW_ = kTouchPanelPx, panelH_ = 0, trayH_ = 0;
    double trayScale_ = 1.0;
    bool hasTray_ = false;
    cairo_surface_t* trayImage_ = nullptr;
    unsigned trayVersion_ = 0, arranged_ = 0;
    Rect frame_ {0, 0, 0, 0}, pcBox_ {0, 0, 0, 0}, memory_ {0, 0, 0, 0}, power_ {0, 0, 0, 0}, link_ {0, 0, 0, 0};  ///< on the panel, from its top left
    const History* graphs_[4] = {};
    double graphNow_ = 0;
    Thresholds thresholds_;
    long long popStates_[kPops] = {};
    bool stay_ = false;
    std::vector<Pop> stayed_;  ///< "stay open": what is open, the oldest first
    bool isOpen(Pop pop) const;
    void close(Pop pop);
    BelowData below_;
    void drawPower(const Pen& pen);
    void drawNetwork(const Pen& pen);
    int signalLinks() const;  ///< bit 0 the dongle, bit 1 home Wi-Fi: with a reading in the last three minutes
    void drawSignal(const Pen& pen);
    void drawGraphs(const Pen& pen, bool pc);
    void drawStream(const Pen& pen);
    void drawLists(const Pen& pen, Pop mode);
    std::vector<PopRow> pcCpuRows_, pcRamRows_;
    bool pcRowsOld_ = false;
    const History *latency_ = nullptr, *mbps_ = nullptr;
    Rect streaming_ {0, 0, 0, 0};

    Hand hands_[2];
    Side open_ = Closed;
    Benchmark bench_;
    bool pcFrames_ = false, benchPc_ = false;
    FontSet fonts_;
    bool pc_ = false, pcNumbers_ = false;
    double budgetMs_ = 1000.0 / 90;
    bool swRunning_ = false, tmRunning_ = false;
    double swTotal_ = 0, swStartedAt_ = 0;
    double tmLeft_ = 0, tmEndsAt_ = 0, tmDoneAt_ = -1;
    double flashUntil_ = 0, pressedAt_ = -1;
    Button flash_ = None;
    long long drawn_ = -1;
    long long beside_ = -1;  ///< what the arrows looked like at the last draw
    bool besideChanged_ = true;
    unsigned presses_ = 0;
    MicState mic_;
    bool pcOwnMic_ = false;
    bool feedUsable() const { return mic_.known && mic_.feed && !pcOwnMic_; }
    std::vector<MicCommand> micCommands_;
    double hintUntil_ = 0;
    unsigned micChanges_ = 0;
    std::vector<float> waves_[2];
    bool wavesPc_ = false;
    double pcMicAt_ = -1e9, waveNow_ = 0;
    double micGain(int which) const;  ///< what its volume lets through
    void drawVoice(const Pen& pen, int which, const Rect& c);
    double spokeAt_[2] = {-1e9, -1e9};
    void slideTo(int which, double u);
    std::vector<PopRow> cpuRows_, ramRows_;
    bool cpuValid_ = false;
    unsigned listVersion_ = 1;  ///< changes with the lists
};
