// Shared drawing parts (colors, fonts, text and rounded boxes, pixel conversion for OpenVR).
#pragma once

#include <cairo.h>

#include <cstdint>
#include <string>
#include <vector>

/** An RGB color (0 to 1). */
struct Color {
    double r, g, b;
};

// The colors are all in theme.h (the contrast check uses the same definitions)

/**
 * The regular and the bold font. Loaded once and reused.
 */
class FontSet {
public:
    FontSet();
    ~FontSet();
    FontSet(const FontSet&) = delete;
    FontSet& operator=(const FontSet&) = delete;

    /**
     * Loads the fonts (nothing to do if the paths are the same). Falls back to fontconfig's "Noto Sans CJK JP".
     * @param regularPath the regular font's path (.ttc: number 0 = Japanese)
     * @param boldPath the bold font's path
     */
    void load(const std::string& regularPath, const std::string& boldPath);

    /** @return the regular font */
    cairo_font_face_t* regular() const { return regular_; }
    /** @return the bold font */
    cairo_font_face_t* bold() const { return bold_; }

private:
    void* ftLibrary_ = nullptr;  ///< FT_Library
    cairo_font_face_t* regular_ = nullptr;
    cairo_font_face_t* bold_ = nullptr;
    std::string regularPath_;
    std::string boldPath_;

    /**
     * Makes a cairo font from a font file.
     * @param path the font file
     * @param bold whether the fallback font is bold
     * @return the font
     */
    cairo_font_face_t* createFace(const std::string& path, bool bold);

    /** Lets go of the loaded fonts. */
    void release();
};

/**
 * The tools used while drawing (cairo and the fonts).
 */
struct Pen {
    cairo_t* cr;
    const FontSet* fonts;

    /**
     * Sets the color.
     * @param c the color
     * @param alpha the opacity
     */
    void color(Color c, double alpha = 1.0) const { cairo_set_source_rgba(cr, c.r, c.g, c.b, alpha); }

    /**
     * Measures a string's width.
     * @param text the string, UTF-8
     * @param size the text size (px)
     * @param isBold whether it is bold
     * @return the width (px)
     */
    double measure(const char* text, double size, bool isBold = false) const;
    double measure(const std::string& text, double size, bool isBold = false) const {
        return measure(text.c_str(), size, isBold);
    }

    /**
     * Draws text.
     * @param x the left edge (the right edge with alignRight)
     * @param y the baseline
     * @param text the string, UTF-8
     * @param size the text size (px)
     * @param c the color
     * @param isBold whether it is bold
     * @param alignRight whether it is right-aligned
     * @return the drawn text's width (px)
     */
    double text(double x, double y, const char* text, double size, Color c, bool isBold = false,
                bool alignRight = false) const;
    double text(double x, double y, const std::string& text, double size, Color c, bool isBold = false,
                bool alignRight = false) const {
        return this->text(x, y, text.c_str(), size, c, isBold, alignRight);
    }

    /**
     * Makes the path of a box with rounded corners.
     * @param x left
     * @param y top
     * @param w width
     * @param h height
     * @param r corner radius
     */
    void roundedRect(double x, double y, double w, double h, double r) const;

    /**
     * Draws a small colored dot (for legends).
     * @param x center x
     * @param y center y
     * @param c the color
     */
    void dot(double x, double y, Color c) const;
};

/**
 * Shrinks text until it fits, and returns the size.
 * @param pen the drawing tools
 * @param text the string
 * @param size the size to start with
 * @param minSize never smaller than this
 * @param maxWidth the width to fit in (px)
 * @param bold whether it is bold
 * @return the text size
 */
double fitSize(const Pen& pen, const char* text, double size, double minSize, double maxWidth, bool bold);
inline double fitSize(const Pen& pen, const std::string& text, double size, double minSize, double maxWidth, bool bold) {
    return fitSize(pen, text.c_str(), size, minSize, maxWidth, bold);
}

/**
 * The baseline that puts text in the vertical middle of a band.
 * @param top the band's top
 * @param h the band's height
 * @param size the text size
 * @return the baseline's y
 */
double centerBaseline(double top, double h, double size);

/**
 * Draws text centered horizontally.
 * @param pen the drawing tools
 * @param cx the middle's x
 * @param baseline the baseline
 * @param text the string
 * @param size the size
 * @param c the color
 * @param bold whether it is bold
 */
void textCentered(const Pen& pen, double cx, double baseline, const char* text, double size, Color c, bool bold);
inline void textCentered(const Pen& pen, double cx, double baseline, const std::string& text, double size, Color c, bool bold) {
    textCentered(pen, cx, baseline, text.c_str(), size, c, bold);
}

/**
 * Draws a card: raised by layered shadows, a fill, an outline (if any), and a 1px highlight inside the top edge.
 * @param pen the drawing tools
 * @param x left
 * @param y top
 * @param w width
 * @param h height
 * @param r corner radius
 * @param fill the fill
 * @param border the outline's color
 * @param borderWidth the outline's width (0: none)
 */
void drawCard(const Pen& pen, double x, double y, double w, double h, double r, Color fill, Color border,
              double borderWidth);

/**
 * Draws an outline (rounded corners).
 * @param pen the drawing tools
 * @param x left
 * @param y top
 * @param w width
 * @param h height
 * @param r corner radius
 * @param c the color
 * @param width the line's width
 */
void strokeRounded(const Pen& pen, double x, double y, double w, double h, double r, Color c, double width);

/**
 * Draws a check mark with lines (no font needed).
 * @param cr cairo
 * @param cx the middle's x
 * @param cy the middle's y
 * @param s the size (px)
 * @param c the color
 */
void drawCheck(cairo_t* cr, double cx, double cy, double s, Color c);

/**
 * Draws a filled circle.
 * @param cr cairo
 * @param cx the middle's x
 * @param cy the middle's y
 * @param r the radius
 * @param c the color
 */
void drawDisc(cairo_t* cr, double cx, double cy, double r, Color c);

/** One part of a segmented pill. */
struct PillPart {
    std::string label;
    bool pressed = false;  ///< held down (the selected part fills darker)
    bool hovered = false;
};

/**
 * The dashboard's segmented pill (Autostart On | Off, Compact, ...), shared by the dashboard and the layout editor
 * so every toggle looks the same: a bordered pill, the parts splitting its width evenly (that's also each part's
 * hit area), the selected part filled in the accent with a ✓.
 * @param parts left to right
 * @param selected index of the selected part (-1 = none)
 * @param usable false = drawn faded, no border
 * @param size label size (shrinks to fit)
 */
void drawSegmentedPill(const Pen& pen, double x, double y, double w, double h, const std::vector<PillPart>& parts,
                       int selected, bool usable, double size = 24);

/**
 * Converts a cairo image (premultiplied ARGB) to non-premultiplied RGBA for OpenVR.
 * @param surface the cairo image (CAIRO_FORMAT_ARGB32)
 * @param out where it goes (resized to width * height * 4 bytes)
 */
void surfaceToRgba(cairo_surface_t* surface, std::vector<uint8_t>& out);
