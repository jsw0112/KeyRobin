#include "PluginEditor.h"

using namespace juce;

Colour ZMColours::forRR (int rr)
{
    static const Colour c[] = { Colour (0xffff8a3d), Colour (0xff3dd6c6), Colour (0xffa98bff), Colour (0xffffd04a),
                                Colour (0xffff6fa5), Colour (0xff6fb8ff), Colour (0xff8be36f), Colour (0xffff5c5c) };
    return c[(jmax (1, rr) - 1) % 8];
}

static bool isBlackKey (int n) { const int pc = n % 12; return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10; }

static String rangeText (int lo, int hi, bool notes)
{
    auto f = [notes] (int v) { return notes ? noteName (v) : String (v); };
    return lo == hi ? f (lo) : f (lo) + " - " + f (hi);
}

static void collectAudioFiles (const File& f, ZoneMapperProcessor& p, Array<File>& out)
{
    if (f.isDirectory())
    {
        for (const auto& entry : RangedDirectoryIterator (f, true, "*", File::findFiles))
            if (p.isAudioFile (entry.getFile())) out.add (entry.getFile());
    }
    else if (p.isAudioFile (f))
        out.add (f);
}

//==============================================================================
// MapGrid
//==============================================================================
MapGrid::MapGrid (ZoneMapperProcessor& p, ViewState& v, ZoneMapperEditor& e) : processor (p), view (v), editor (e)
{
    setWantsKeyboardFocus (true);
}

float MapGrid::keyToX (float key) const { return (key - view.viewLo) / (view.viewHi - view.viewLo) * (float) getWidth(); }
float MapGrid::xToKey (float x) const   { return view.viewLo + x / (float) jmax (1, getWidth()) * (view.viewHi - view.viewLo); }
float MapGrid::velToY (float vel) const { return (127.0f - vel) / 127.0f * (float) getHeight(); }
float MapGrid::yToVel (float y) const   { return 127.0f - y / (float) jmax (1, getHeight()) * 127.0f; }

Rectangle<float> MapGrid::zoneRect (const Zone& z) const
{
    const float off = (float) jmin (4, z.rr - 1) * 3.0f;   // stacked round robins sit slightly offset
    return Rectangle<float>::leftTopRightBottom (keyToX ((float) z.loKey), velToY ((float) z.hiVel),
                                                 keyToX ((float) z.hiKey + 1.0f), velToY ((float) z.loVel - 1.0f))
        .translated (off, off);
}

void MapGrid::paint (Graphics& g)
{
    const auto& ins = processor.getInstrument();
    g.fillAll (ZMColours::panel);

    // key columns
    const int k0 = jmax (0, (int) std::floor (view.viewLo)), k1 = jmin (127, (int) std::ceil (view.viewHi));
    for (int k = k0; k <= k1; ++k)
    {
        const float x0 = keyToX ((float) k), x1 = keyToX ((float) k + 1.0f);
        if (isBlackKey (k))
        {
            g.setColour (Colours::black.withAlpha (0.18f));
            g.fillRect (x0, 0.0f, x1 - x0, (float) getHeight());
        }
        g.setColour (k % 12 == 0 ? ZMColours::line.brighter (0.25f) : ZMColours::line.withAlpha (0.5f));
        g.drawVerticalLine ((int) x0, 0.0f, (float) getHeight());
    }
    // velocity guides
    g.setFont (Font (FontOptions (11.0f)));
    for (int v : { 32, 64, 96 })
    {
        const float y = velToY ((float) v);
        g.setColour (ZMColours::line);
        g.drawHorizontalLine ((int) y, 0.0f, (float) getWidth());
        g.setColour (ZMColours::dim.withAlpha (0.7f));
        g.drawText ("vel " + String (v), 4, (int) y - 14, 60, 13, Justification::left);
    }

    if (ins.zones.empty())
    {
        g.setColour (ZMColours::dim);
        g.setFont (Font (FontOptions (18.0f, Font::bold)));
        g.drawText ("Drag samples (or a folder) here", getLocalBounds().translated (0, -14), Justification::centred);
        g.setFont (Font (FontOptions (13.5f)));
        g.drawText ("Drop them over the key where they should start. You'll get a choice of how to map them.",
                    getLocalBounds().translated (0, 14), Justification::centred);
    }

    // zones: unselected first, then selected on top
    for (int pass = 0; pass < 2; ++pass)
    {
        for (auto& z : ins.zones)
        {
            const bool sel = view.isSelected (z.id);
            if ((pass == 1) != sel) continue;
            auto r = zoneRect (z);
            if (r.getRight() < 0 || r.getX() > getWidth()) continue;
            const auto col = ZMColours::forRR (z.rr);
            const bool missing = processor.getSample (z.path) == nullptr;
            const float fl = flash.count (z.id) ? flash[z.id] : 0.0f;

            g.setColour (col.withAlpha (sel ? 0.55f : 0.28f).interpolatedWith (Colours::white, fl * 0.5f));
            g.fillRoundedRectangle (r.reduced (0.5f), 3.0f);
            g.setColour (missing ? ZMColours::red : (sel ? Colours::white : col));
            g.drawRoundedRectangle (r.reduced (0.5f), 3.0f, sel ? 2.0f : 1.2f);

            // root marker
            if (z.root >= z.loKey && z.root <= z.hiKey)
            {
                const float rx0 = keyToX ((float) z.root), rx1 = keyToX ((float) z.root + 1.0f);
                Path tri;
                tri.addTriangle (rx0, r.getBottom(), rx1, r.getBottom(), (rx0 + rx1) * 0.5f, r.getBottom() - jmin (8.0f, r.getHeight() * 0.3f));
                g.setColour (Colours::white.withAlpha (0.85f));
                g.fillPath (tri);
            }

            if (r.getWidth() > 34 && r.getHeight() > 16)
            {
                g.setColour (ZMColours::text);
                g.setFont (Font (FontOptions (11.5f)));
                String label = z.name;
                if (z.rr > 1 || r.getWidth() > 90) label = "RR" + String (z.rr) + "  " + label;
                g.drawFittedText (label, r.reduced (4.0f, 2.0f).toNearestInt(), Justification::topLeft, 2, 0.8f);
            }
        }
    }

    if (drag == Drag::rubberBand && ! rubber.isEmpty())
    {
        g.setColour (ZMColours::teal.withAlpha (0.15f));
        g.fillRect (rubber);
        g.setColour (ZMColours::teal);
        g.drawRect (rubber, 1.0f);
    }

    if (dropKey >= 0)
    {
        const float x = keyToX ((float) dropKey);
        g.setColour (ZMColours::teal);
        g.fillRect (x, 0.0f, jmax (3.0f, keyToX ((float) dropKey + 1.0f) - x), (float) getHeight());
        g.setFont (Font (FontOptions (13.0f, Font::bold)));
        g.drawText ("drop at " + noteName (dropKey), (int) x + 6, 6, 120, 18, Justification::left);
    }

    if (hoverText.isNotEmpty())
    {
        g.setFont (Font (FontOptions (12.0f)));
        const int w = GlyphArrangement::getStringWidthInt (g.getCurrentFont(), hoverText) + 14;
        Rectangle<int> box (getWidth() - w - 6, 6, w, 20);
        g.setColour (ZMColours::bg.withAlpha (0.85f));
        g.fillRoundedRectangle (box.toFloat(), 4.0f);
        g.setColour (ZMColours::text);
        g.drawText (hoverText, box, Justification::centred);
    }
}

int MapGrid::zoneAt (Point<float> p, bool cycle) const
{
    const auto& zones = processor.getInstrument().zones;
    std::vector<int> hits;
    for (int i = (int) zones.size(); --i >= 0;)
        if (zoneRect (zones[(size_t) i]).contains (p)) hits.push_back (i);
    if (hits.empty()) return -1;
    // prefer an already-selected zone (so dragging a selection works), cycling on repeated clicks
    if (cycle && hits.size() > 1)
    {
        auto it = std::find (hits.begin(), hits.end(), lastClickedIndex);
        if (it != hits.end()) return *(std::next (it) == hits.end() ? hits.begin() : std::next (it));
    }
    for (int h : hits) if (view.isSelected (zones[(size_t) h].id)) return h;
    return hits.front();
}

MapGrid::Drag MapGrid::edgeAt (const Zone& z, Point<float> p) const
{
    const auto r = zoneRect (z);
    if (! r.expanded (3.0f).contains (p)) return Drag::none;
    const float e = jmin (6.0f, r.getWidth() * 0.25f), ev = jmin (5.0f, r.getHeight() * 0.25f);
    if (std::abs (p.x - r.getX()) <= e) return Drag::resizeLeft;
    if (std::abs (p.x - r.getRight()) <= e) return Drag::resizeRight;
    if (std::abs (p.y - r.getY()) <= ev) return Drag::resizeTop;
    if (std::abs (p.y - r.getBottom()) <= ev) return Drag::resizeBottom;
    return Drag::move;
}

void MapGrid::mouseMove (const MouseEvent& e)
{
    const int i = zoneAt (e.position, false);
    String t;
    MouseCursor mc = MouseCursor::NormalCursor;
    if (i >= 0)
    {
        const auto& z = processor.getInstrument().zones[(size_t) i];
        t = z.name + "   keys " + rangeText (z.loKey, z.hiKey, true) + "   vel " + rangeText (z.loVel, z.hiVel, false)
            + "   root " + noteName (z.root) + "   RR " + String (z.rr);
        switch (edgeAt (z, e.position))
        {
            case Drag::resizeLeft: case Drag::resizeRight: mc = MouseCursor::LeftRightResizeCursor; break;
            case Drag::resizeTop: case Drag::resizeBottom: mc = MouseCursor::UpDownResizeCursor; break;
            case Drag::none: case Drag::move: case Drag::rubberBand: default: mc = MouseCursor::DraggingHandCursor; break;
        }
    }
    else
    {
        const int k = jlimit (0, 127, (int) xToKey (e.position.x));
        t = noteName (k) + "   vel " + String (jlimit (1, 127, roundToInt (yToVel (e.position.y))));
    }
    setMouseCursor (mc);
    if (t != hoverText) { hoverText = t; repaint(); }
}

void MapGrid::mouseExit (const MouseEvent&)
{
    hoverText.clear();
    repaint();
}

void MapGrid::mouseDown (const MouseEvent& e)
{
    grabKeyboardFocus();
    undoPushed = false;
    dragStart = e.position;
    const auto& zones = processor.getInstrument().zones;
    const bool additive = e.mods.isShiftDown() || e.mods.isCommandDown();
    collapseOnUpId.clear();
    const int i = zoneAt (e.position, ! additive && e.getNumberOfClicks() == 1 && lastClickedIndex >= 0
                                          && view.selected.size() == 1);

    if (i < 0)
    {
        if (! additive) view.selected.clear();
        drag = Drag::rubberBand;
        rubber = {};
        editor.selectionChanged();
        return;
    }

    const auto& z = zones[(size_t) i];
    if (additive)
    {
        if (view.isSelected (z.id)) view.selected.removeString (z.id);
        else view.selected.add (z.id);
    }
    else if (! view.isSelected (z.id))
    {
        view.selected.clearQuick();
        view.selected.add (z.id);
    }
    else if (view.selected.size() > 1)
        collapseOnUpId = z.id;   // a plain click (no drag) on part of a group selects just that zone
    lastClickedIndex = i;

    drag = edgeAt (z, e.position);
    dragZoneId = z.id;
    dragOriginal.clear();
    for (auto& o : zones) if (view.isSelected (o.id)) dragOriginal.push_back (o);
    editor.selectionChanged();
}

void MapGrid::mouseDrag (const MouseEvent& e)
{
    if (drag == Drag::rubberBand)
    {
        rubber = Rectangle<float> (dragStart, e.position);
        StringArray sel;
        if (e.mods.isShiftDown()) sel = view.selected;
        for (auto& z : processor.getInstrument().zones)
            if (zoneRect (z).intersects (rubber)) sel.addIfNotAlreadyThere (z.id);
        view.selected = sel;
        editor.selectionChanged();
        return;
    }
    if (drag == Drag::none || dragOriginal.empty() || e.getDistanceFromDragStart() < 3) return;

    const float keyW = (float) getWidth() / (view.viewHi - view.viewLo);
    const float velH = (float) getHeight() / 127.0f;
    const int dk = roundToInt ((e.position.x - dragStart.x) / keyW);
    const int dv = roundToInt (-(e.position.y - dragStart.y) / velH);

    const auto mode = drag;
    const auto targetId = dragZoneId;
    const auto originals = dragOriginal;
    processor.edit ([&] (Instrument& ins)
    {
        for (auto& o : originals)
        {
            auto* z = ins.find (o.id);
            if (z == nullptr) continue;
            switch (mode)
            {
                case Drag::move:
                {
                    const int k = jlimit (-o.loKey, 127 - o.hiKey, dk);
                    const int v = jlimit (1 - o.loVel, 127 - o.hiVel, dv);
                    z->loKey = o.loKey + k; z->hiKey = o.hiKey + k; z->root = jlimit (0, 127, o.root + k);
                    z->loVel = o.loVel + v; z->hiVel = o.hiVel + v;
                    break;
                }
                case Drag::resizeLeft:   if (o.id == targetId) z->loKey = jlimit (0, o.hiKey, o.loKey + dk); break;
                case Drag::resizeRight:  if (o.id == targetId) z->hiKey = jlimit (o.loKey, 127, o.hiKey + dk); break;
                case Drag::resizeTop:    if (o.id == targetId) z->hiVel = jlimit (o.loVel, 127, o.hiVel + dv); break;
                case Drag::resizeBottom: if (o.id == targetId) z->loVel = jlimit (1, o.hiVel, o.loVel + dv); break;
                default: break;
            }
        }
    }, ! undoPushed);
    undoPushed = true;
}

void MapGrid::mouseUp (const MouseEvent&)
{
    if (collapseOnUpId.isNotEmpty() && ! undoPushed)
    {
        view.selected.clearQuick();
        view.selected.add (collapseOnUpId);
        editor.selectionChanged();
    }
    collapseOnUpId.clear();
    drag = Drag::none;
    rubber = {};
    repaint();
}

void MapGrid::mouseDoubleClick (const MouseEvent& e)
{
    const int i = zoneAt (e.position, false);
    if (i >= 0) editor.audition (processor.getInstrument().zones[(size_t) i]);
}

void MapGrid::mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w)
{
    const float span = view.viewHi - view.viewLo;
    if (e.mods.isCommandDown() || e.mods.isCtrlDown())
    {
        const float anchor = xToKey (e.position.x);
        const float newSpan = jlimit (12.0f, 128.0f, span * (w.deltaY > 0 ? 0.85f : 1.0f / 0.85f));
        const float frac = (anchor - view.viewLo) / span;
        view.viewLo = anchor - frac * newSpan;
        view.viewHi = view.viewLo + newSpan;
    }
    else
    {
        const float d = (std::abs (w.deltaX) > std::abs (w.deltaY) ? -w.deltaX : -w.deltaY) * span * 0.25f;
        view.viewLo += d; view.viewHi += d;
    }
    if (view.viewLo < 0.0f)   { view.viewHi -= view.viewLo; view.viewLo = 0.0f; }
    if (view.viewHi > 128.0f) { view.viewLo -= view.viewHi - 128.0f; view.viewHi = 128.0f; }
    view.viewLo = jmax (0.0f, view.viewLo);
    if (auto* p = getParentComponent()) p->repaint();
    repaint();
    editor.selectionChanged();   // repaints the key strip too
}

bool MapGrid::isInterestedInFileDrag (const StringArray& files)
{
    for (auto& f : files)
        if (File (f).isDirectory() || processor.isAudioFile (File (f))) return true;
    return false;
}

void MapGrid::filesDropped (const StringArray& paths, int x, int y)
{
    dropKey = -1;
    Array<File> files;
    for (auto& p : paths) collectAudioFiles (File (p), processor, files);
    AutoMap::sortNaturally (files);
    const int i = zoneAt ({ (float) x, (float) y }, false);
    const String onZone = i >= 0 ? processor.getInstrument().zones[(size_t) i].id : String();
    repaint();
    if (! files.isEmpty())
        editor.showDropMenu (files, jlimit (0, 127, (int) xToKey ((float) x)), onZone);
}

void MapGrid::tick()
{
    const auto& zones = processor.getInstrument().zones;
    lastHits.resize (zones.size(), 0);
    bool dirty = false;
    for (size_t i = 0; i < zones.size(); ++i)
    {
        const auto h = processor.getZoneHitCount ((int) i);
        if (h != lastHits[i]) { lastHits[i] = h; flash[zones[i].id] = 1.0f; dirty = true; }
    }
    for (auto it = flash.begin(); it != flash.end();)
    {
        it->second *= 0.8f;
        dirty = true;
        it = it->second < 0.03f ? flash.erase (it) : std::next (it);
    }
    if (dirty) repaint();
}

//==============================================================================
// KeyStrip
//==============================================================================
KeyStrip::KeyStrip (ZoneMapperProcessor& p, ViewState& v, MapGrid& g) : processor (p), view (v), grid (g)
{
    processor.keyboardState.addListener (this);
}

KeyStrip::~KeyStrip()
{
    processor.keyboardState.removeListener (this);
}

void KeyStrip::paint (Graphics& g)
{
    g.fillAll (ZMColours::bg);
    std::set<int> mapped, roots;
    for (auto& z : processor.getInstrument().zones)
    {
        for (int k = z.loKey; k <= z.hiKey; ++k) mapped.insert (k);
        roots.insert (z.root);
    }
    const int k0 = jmax (0, (int) std::floor (view.viewLo)), k1 = jmin (127, (int) std::ceil (view.viewHi));
    const float h = (float) getHeight();
    for (int k = k0; k <= k1; ++k)
    {
        const float x0 = grid.keyToX ((float) k), x1 = grid.keyToX ((float) k + 1.0f);
        const bool black = isBlackKey (k);
        const bool down = processor.keyboardState.isNoteOnForChannels (0xffff, k);
        auto col = black ? Colour (0xff2a2d35) : Colour (0xffe9eaee);
        if (! mapped.count (k)) col = col.interpolatedWith (ZMColours::bg, 0.45f);
        if (down) col = ZMColours::accent;
        g.setColour (col);
        g.fillRect (x0 + 0.5f, 0.0f, jmax (1.0f, x1 - x0 - 1.0f), black ? h * 0.72f : h);
        if (black && ! down)
        {
            g.setColour (Colour (0xffcfd1d6).interpolatedWith (ZMColours::bg, mapped.count (k) ? 0.0f : 0.45f));
            g.fillRect (x0 + 0.5f, h * 0.72f, jmax (1.0f, x1 - x0 - 1.0f), h * 0.28f);
        }
        if (roots.count (k))
        {
            g.setColour (ZMColours::accent);
            g.fillEllipse (Rectangle<float> (5.0f, 5.0f).withCentre ({ (x0 + x1) * 0.5f, h - 7.0f }));
        }
        if (k % 12 == 0 && x1 - x0 > 3.0f)
        {
            g.setColour (Colours::black.withAlpha (0.65f));
            g.setFont (Font (FontOptions (10.5f, Font::bold)));
            g.drawText (noteName (k), (int) x0 + 1, (int) (h * 0.35f), 40, 14, Justification::left);
        }
    }
}

void KeyStrip::play (const MouseEvent& e)
{
    const int note = jlimit (0, 127, (int) grid.xToKey (e.position.x));
    if (note == heldNote) return;
    if (heldNote >= 0) processor.keyboardState.noteOff (1, heldNote, 0.0f);
    // lower on the key = louder
    const float vel = jlimit (0.05f, 1.0f, e.position.y / (float) getHeight());
    processor.keyboardState.noteOn (1, note, vel);
    heldNote = note;
}

void KeyStrip::mouseDown (const MouseEvent& e) { play (e); }
void KeyStrip::mouseDrag (const MouseEvent& e) { play (e); }
void KeyStrip::mouseUp (const MouseEvent&)
{
    if (heldNote >= 0) processor.keyboardState.noteOff (1, heldNote, 0.0f);
    heldNote = -1;
}

//==============================================================================
// ZoneList
//==============================================================================
ZoneList::ZoneList (ZoneMapperProcessor& p, ViewState& v, ZoneMapperEditor& e)
    : processor (p), view (v), editor (e), table ("zones", this)
{
    auto& h = table.getHeader();
    h.addColumn ("Sample", 1, 110, 60, 400, TableHeaderComponent::notSortable);
    h.addColumn ("Root", 2, 44, 36, 60, TableHeaderComponent::notSortable);
    h.addColumn ("Keys", 3, 74, 50, 100, TableHeaderComponent::notSortable);
    h.addColumn ("Vel", 4, 58, 40, 80, TableHeaderComponent::notSortable);
    h.addColumn ("RR", 5, 32, 28, 50, TableHeaderComponent::notSortable);
    h.setStretchToFitActive (true);
    table.setMultipleSelectionEnabled (true);
    table.setRowHeight (22);
    table.setColour (ListBox::backgroundColourId, ZMColours::panel);
    table.setColour (ListBox::outlineColourId, ZMColours::line);
    table.setOutlineThickness (1);
    h.setColour (TableHeaderComponent::backgroundColourId, ZMColours::panelHi);
    h.setColour (TableHeaderComponent::textColourId, ZMColours::dim);
    addAndMakeVisible (table);
}

int ZoneList::getNumRows() { return (int) processor.getInstrument().zones.size(); }

void ZoneList::paintRowBackground (Graphics& g, int row, int w, int h, bool selected)
{
    g.fillAll (selected ? ZMColours::accent.withAlpha (0.28f) : (row % 2 ? ZMColours::panel : ZMColours::panel.brighter (0.03f)));
    const auto& zones = processor.getInstrument().zones;
    if (row < (int) zones.size())
    {
        g.setColour (ZMColours::forRR (zones[(size_t) row].rr));
        g.fillRect (0, 2, 3, h - 4);
    }
    ignoreUnused (w);
}

void ZoneList::paintCell (Graphics& g, int row, int col, int w, int h, bool)
{
    const auto& zones = processor.getInstrument().zones;
    if (row >= (int) zones.size()) return;
    const auto& z = zones[(size_t) row];
    String t;
    switch (col)
    {
        case 1: t = z.name; break;
        case 2: t = noteName (z.root); break;
        case 3: t = rangeText (z.loKey, z.hiKey, true); break;
        case 4: t = rangeText (z.loVel, z.hiVel, false); break;
        case 5: t = String (z.rr); break;
        default: break;
    }
    const bool missing = col == 1 && processor.getSample (z.path) == nullptr;
    g.setColour (missing ? ZMColours::red : ZMColours::text);
    g.setFont (Font (FontOptions (12.5f)));
    g.drawText (missing ? t + " (missing)" : t, 6, 0, w - 8, h, Justification::centredLeft);
}

void ZoneList::selectedRowsChanged (int)
{
    if (updating) return;
    const auto& zones = processor.getInstrument().zones;
    view.selected.clear();
    for (int i = 0; i < (int) zones.size(); ++i)
        if (table.isRowSelected (i)) view.selected.add (zones[(size_t) i].id);
    editor.selectionChanged();
}

void ZoneList::cellDoubleClicked (int row, int, const MouseEvent&)
{
    const auto& zones = processor.getInstrument().zones;
    if (row < (int) zones.size()) editor.audition (zones[(size_t) row]);
}

void ZoneList::deleteKeyPressed (int) { editor.deleteSelected(); }

void ZoneList::refresh()
{
    const ScopedValueSetter<bool> s (updating, true);
    table.updateContent();
    SparseSet<int> rows;
    const auto& zones = processor.getInstrument().zones;
    for (int i = 0; i < (int) zones.size(); ++i)
        if (view.isSelected (zones[(size_t) i].id)) rows.addRange ({ i, i + 1 });
    table.setSelectedRows (rows, dontSendNotification);
    table.repaint();
}

//==============================================================================
// WaveEditor
//==============================================================================
WaveEditor::WaveEditor (ZoneMapperProcessor& p) : processor (p) {}

void WaveEditor::setZone (const String& id) { zoneId = id; repaint(); }

float WaveEditor::fracToX (double f) const  { return 6.0f + (float) f * (float) (getWidth() - 12); }
double WaveEditor::xToFrac (float x) const  { return jlimit (0.0, 1.0, (x - 6.0) / jmax (1.0, (double) getWidth() - 12.0)); }

void WaveEditor::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (ZMColours::bg);
    g.fillRoundedRectangle (r, 6.0f);
    const auto& ins = processor.getInstrument();
    const int idx = ins.indexOf (zoneId);
    if (idx < 0)
    {
        g.setColour (ZMColours::dim);
        g.setFont (Font (FontOptions (12.5f)));
        g.drawText ("Select one zone to trim or loop it", getLocalBounds(), Justification::centred);
        return;
    }
    const auto& z = ins.zones[(size_t) idx];
    auto s = processor.getSample (z.path);
    if (s == nullptr)
    {
        g.setColour (ZMColours::red);
        g.drawText ("Sample file not found", getLocalBounds(), Justification::centred);
        return;
    }

    const float mid = r.getCentreY(), half = r.getHeight() * 0.42f;
    const int n = (int) s->peaks.size();
    float mx = 0.0f; for (auto p : s->peaks) mx = jmax (mx, p);
    const float norm = mx > 0 ? 1.0f / mx : 1.0f;
    const float xs = fracToX (z.start), xe = fracToX (z.end);

    if (z.loop && ! z.oneShot)
    {
        g.setColour (ZMColours::accent.withAlpha (0.18f));
        g.fillRect (Rectangle<float>::leftTopRightBottom (fracToX (z.loopStart), r.getY(), fracToX (z.loopEnd), r.getBottom()));
    }
    for (int px = 6; px < getWidth() - 6; ++px)
    {
        const double f = xToFrac ((float) px);
        const float p = s->peaks[(size_t) jlimit (0, n - 1, (int) (f * n))] * norm;
        const bool inside = px >= xs && px <= xe;
        g.setColour (inside ? ZMColours::teal : ZMColours::teal.withAlpha (0.25f));
        g.drawVerticalLine (px, mid - p * half, mid + p * half + 1.0f);
    }
    auto marker = [&] (double f, Colour c, const String& label)
    {
        const float x = fracToX (f);
        g.setColour (c);
        g.fillRect (x - 1.0f, r.getY(), 2.0f, r.getHeight());
        g.setFont (Font (FontOptions (10.5f, Font::bold)));
        g.drawText (label, (int) x + 3, (int) r.getY() + 2, 40, 12, Justification::left);
    };
    marker (z.start, Colours::white, "S");
    marker (z.end, Colours::white, "E");
    if (z.loop && ! z.oneShot)
    {
        marker (z.loopStart, ZMColours::accent, "L");
        marker (z.loopEnd, ZMColours::accent, "L");
    }
}

WaveEditor::Marker WaveEditor::markerAt (float x) const
{
    const auto& ins = processor.getInstrument();
    const int idx = ins.indexOf (zoneId);
    if (idx < 0) return Marker::none;
    const auto& z = ins.zones[(size_t) idx];
    struct C { Marker m; double f; };
    std::vector<C> cands { { Marker::start, z.start }, { Marker::end, z.end } };
    if (z.loop && ! z.oneShot) { cands.push_back ({ Marker::loopStart, z.loopStart }); cands.push_back ({ Marker::loopEnd, z.loopEnd }); }
    Marker best = Marker::none; float bestD = 7.0f;
    for (auto& c : cands)
    {
        const float d = std::abs (fracToX (c.f) - x);
        if (d < bestD) { bestD = d; best = c.m; }
    }
    return best;
}

void WaveEditor::mouseMove (const MouseEvent& e)
{
    setMouseCursor (markerAt (e.position.x) != Marker::none ? MouseCursor::LeftRightResizeCursor : MouseCursor::NormalCursor);
}

void WaveEditor::mouseDown (const MouseEvent& e)
{
    dragging = markerAt (e.position.x);
    if (dragging != Marker::none) processor.pushUndoPoint();
}

void WaveEditor::mouseDrag (const MouseEvent& e)
{
    if (dragging == Marker::none) return;
    const double f = xToFrac (e.position.x);
    const auto which = dragging;
    const auto id = zoneId;
    processor.edit ([&] (Instrument& ins)
    {
        auto* z = ins.find (id);
        if (z == nullptr) return;
        switch (which)
        {
            case Marker::start:     z->start = jmin (f, z->end - 0.001); break;
            case Marker::end:       z->end = jmax (f, z->start + 0.001); break;
            case Marker::loopStart: z->loopStart = jmin (f, z->loopEnd - 0.001); break;
            case Marker::loopEnd:   z->loopEnd = jmax (f, z->loopStart + 0.001); break;
            default: break;
        }
    }, false);
}

void WaveEditor::mouseUp (const MouseEvent&) { dragging = Marker::none; }

//==============================================================================
// Inspector
//==============================================================================
Inspector::Inspector (ZoneMapperProcessor& p, ViewState& v, ZoneMapperEditor& e)
    : processor (p), view (v), editor (e), wave (p)
{
    addField ("Root key", 0, 127, 1, [] (const Zone& z) { return (double) z.root; },
              [] (Zone& z, double v) { z.root = (int) v; }, true);
    addField ("Low key", 0, 127, 1, [] (const Zone& z) { return (double) z.loKey; },
              [] (Zone& z, double v) { z.loKey = (int) v; z.hiKey = jmax (z.hiKey, z.loKey); }, true);
    addField ("High key", 0, 127, 1, [] (const Zone& z) { return (double) z.hiKey; },
              [] (Zone& z, double v) { z.hiKey = (int) v; z.loKey = jmin (z.loKey, z.hiKey); }, true);
    addField ("Low velocity", 1, 127, 1, [] (const Zone& z) { return (double) z.loVel; },
              [] (Zone& z, double v) { z.loVel = (int) v; z.hiVel = jmax (z.hiVel, z.loVel); });
    addField ("High velocity", 1, 127, 1, [] (const Zone& z) { return (double) z.hiVel; },
              [] (Zone& z, double v) { z.hiVel = (int) v; z.loVel = jmin (z.loVel, z.hiVel); });
    addField ("Round robin", 1, 16, 1, [] (const Zone& z) { return (double) z.rr; },
              [] (Zone& z, double v) { z.rr = (int) v; });
    addField ("Tune", -100, 100, 1, [] (const Zone& z) { return (double) z.tuneCents; },
              [] (Zone& z, double v) { z.tuneCents = (float) v; }, false, " ct");
    addField ("Volume", -36, 12, 0.1, [] (const Zone& z) { return (double) z.gainDb; },
              [] (Zone& z, double v) { z.gainDb = (float) v; }, false, " dB");
    addField ("Pan", -100, 100, 1, [] (const Zone& z) { return (double) z.pan * 100.0; },
              [] (Zone& z, double v) { z.pan = (float) (v / 100.0); }, false, "");

    for (auto* t : { &oneShot, &loop })
    {
        t->setColour (ToggleButton::textColourId, ZMColours::text);
        t->setColour (ToggleButton::tickColourId, ZMColours::accent);
        addAndMakeVisible (*t);
    }
    oneShot.onClick = [this] { if (! updating) { const bool on = oneShot.getToggleState(); applyToSelection ([on] (Zone& z) { z.oneShot = on; }, true); } };
    loop.onClick = [this] { if (! updating) { const bool on = loop.getToggleState(); applyToSelection ([on] (Zone& z) { z.loop = on; }, true); } };

    audition.onClick = [this]
    {
        if (view.selected.isEmpty()) return;
        if (auto* z = const_cast<Instrument&> (processor.getInstrument()).find (view.selected[0])) editor.audition (*z);
    };
    remove.onClick = [this] { editor.deleteSelected(); };
    addAndMakeVisible (audition);
    addAndMakeVisible (remove);
    addAndMakeVisible (wave);
    refresh();
}

void Inspector::addField (const String& name, double lo, double hi, double step,
                          std::function<double (const Zone&)> read, std::function<void (Zone&, double)> apply,
                          bool isNote, const String& suffix)
{
    auto f = std::make_unique<Field>();
    f->label.setText (name, dontSendNotification);
    f->label.setColour (Label::textColourId, ZMColours::dim);
    f->label.setFont (Font (FontOptions (12.5f)));
    f->slider.setRange (lo, hi, step);
    f->slider.setColour (Slider::trackColourId, ZMColours::accent.withAlpha (0.35f));
    f->slider.setColour (Slider::backgroundColourId, ZMColours::bg);
    f->slider.setColour (Slider::textBoxTextColourId, ZMColours::text);
    f->slider.setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
    f->slider.setVelocityBasedMode (true);
    f->slider.setVelocityModeParameters (0.6, 1, 0.05, false);
    if (isNote)
    {
        f->slider.textFromValueFunction = [] (double v) { return noteName ((int) v) + "  (" + String ((int) v) + ")"; };
        f->slider.valueFromTextFunction = [] (const String& t) { const int n = parseNoteName (t.upToFirstOccurrenceOf (" ", false, false)); return n >= 0 ? (double) n : 60.0; };
    }
    else if (suffix.isNotEmpty())
        f->slider.setTextValueSuffix (suffix);
    f->read = std::move (read);
    f->apply = std::move (apply);
    auto* raw = f.get();
    raw->slider.onDragStart = [this] { processor.pushUndoPoint(); };
    raw->slider.onValueChange = [this, raw]
    {
        if (updating) return;
        const double v = raw->slider.getValue();
        const bool dragging = raw->slider.isMouseButtonDown();
        applyToSelection ([raw, v] (Zone& z) { raw->apply (z, v); }, ! dragging);
    };
    addAndMakeVisible (raw->label);
    addAndMakeVisible (raw->slider);
    fields.push_back (std::move (f));
}

void Inspector::applyToSelection (const std::function<void (Zone&)>& fn, bool pushUndo)
{
    if (view.selected.isEmpty()) return;
    const auto sel = view.selected;
    processor.edit ([&] (Instrument& ins)
    {
        for (auto& id : sel)
            if (auto* z = ins.find (id)) fn (*z);
    }, pushUndo);
}

void Inspector::refresh()
{
    const ScopedValueSetter<bool> s (updating, true);
    const auto& ins = processor.getInstrument();
    const Zone* first = nullptr;
    int count = 0;
    for (auto& z : ins.zones)
        if (view.isSelected (z.id)) { if (first == nullptr) first = &z; ++count; }

    const bool any = first != nullptr;
    for (auto& f : fields)
    {
        f->slider.setEnabled (any);
        f->slider.setAlpha (any ? 1.0f : 0.35f);
        f->label.setAlpha (any ? 1.0f : 0.5f);
        if (any) f->slider.setValue (f->read (*first), dontSendNotification);
    }
    oneShot.setEnabled (any); loop.setEnabled (any); audition.setEnabled (any); remove.setEnabled (any);
    if (any)
    {
        oneShot.setToggleState (first->oneShot, dontSendNotification);
        loop.setToggleState (first->loop, dontSendNotification);
    }
    header = count == 0 ? "No zone selected" : count == 1 ? first->name : String (count) + " zones selected";
    subHeader = count == 1 ? File (first->path).getFullPathName()
              : count > 1 ? "Changes apply to all selected zones" : "Click a zone in the map or the list";
    wave.setZone (count == 1 ? first->id : String());
    repaint();
}

void Inspector::paint (Graphics& g)
{
    g.fillAll (ZMColours::panel);
    g.setColour (ZMColours::text);
    g.setFont (Font (FontOptions (15.0f, Font::bold)));
    g.drawFittedText (header, 12, 8, getWidth() - 24, 20, Justification::left, 1);
    g.setColour (ZMColours::dim);
    g.setFont (Font (FontOptions (11.0f)));
    g.drawFittedText (subHeader, 12, 28, getWidth() - 24, 28, Justification::topLeft, 2, 0.8f);
}

void Inspector::resized()
{
    auto r = getLocalBounds().reduced (12, 0);
    r.removeFromTop (60);
    for (auto& f : fields)
    {
        auto row = r.removeFromTop (26);
        f->label.setBounds (row.removeFromLeft (96));
        f->slider.setBounds (row.reduced (0, 2));
        r.removeFromTop (3);
    }
    r.removeFromTop (4);
    oneShot.setBounds (r.removeFromTop (24));
    loop.setBounds (r.removeFromTop (24));
    r.removeFromTop (8);
    auto bottom = r.removeFromBottom (30);
    audition.setBounds (bottom.removeFromLeft (bottom.getWidth() / 2 - 4));
    bottom.removeFromLeft (8);
    remove.setBounds (bottom);
    r.removeFromBottom (10);
    wave.setBounds (r.withHeight (jmin (r.getHeight(), 140)).withY (r.getBottom() - jmin (r.getHeight(), 140)));
}

//==============================================================================
// Editor
//==============================================================================
ZoneMapperEditor::ZoneMapperEditor (ZoneMapperProcessor& p)
    : AudioProcessorEditor (&p), processor (p),
      grid (p, view, *this), keys (p, view, grid), list (p, view, *this), inspector (p, view, *this)
{
    lnf.setColourScheme (LookAndFeel_V4::getDarkColourScheme());
    lnf.setColour (ResizableWindow::backgroundColourId, ZMColours::bg);
    lnf.setColour (TextButton::buttonColourId, ZMColours::panelHi);
    lnf.setColour (TextButton::textColourOffId, ZMColours::text);
    lnf.setColour (ComboBox::backgroundColourId, ZMColours::panelHi);
    lnf.setColour (ComboBox::outlineColourId, ZMColours::line);
    lnf.setColour (PopupMenu::backgroundColourId, ZMColours::panelHi);
    lnf.setColour (PopupMenu::highlightedBackgroundColourId, ZMColours::accent.withAlpha (0.6f));
    lnf.setColour (Slider::rotarySliderFillColourId, ZMColours::accent);
    lnf.setColour (Slider::thumbColourId, ZMColours::accent);
    lnf.setColour (Label::textColourId, ZMColours::text);
    setLookAndFeel (&lnf);

    for (auto* b : { &newButton, &openButton, &saveButton, &saveAsButton, &addButton, &toolsButton, &exportButton, &undoButton, &redoButton })
        addAndMakeVisible (*b);
    addButton.setColour (TextButton::buttonColourId, ZMColours::accent.darker (0.3f));
    newButton.onClick = [this] { processor.newInstrument(); view.selected.clear(); setStatus ("New instrument"); };
    openButton.onClick = [this] { openProject(); };
    saveButton.onClick = [this] { saveProject (false); };
    saveAsButton.onClick = [this] { saveProject (true); };
    addButton.onClick = [this] { addSamples(); };
    toolsButton.onClick = [this] { showToolsMenu(); };
    exportButton.onClick = [this] { showExportMenu(); };
    undoButton.onClick = [this] { processor.undo(); };
    redoButton.onClick = [this] { processor.redo(); };
    undoButton.setTooltip ("Undo (Cmd+Z)");
    redoButton.setTooltip ("Redo (Shift+Cmd+Z)");
    addButton.setTooltip ("Choose audio files to add. You can also drag files or folders onto the map.");
    toolsButton.setTooltip ("Auto-mapping tools for the selected zones");
    exportButton.setTooltip ("Save the instrument for other samplers (SFZ, Decent Sampler)");

    fitButton.setTooltip ("Zoom the map to show every zone. Scroll to move along the keyboard; Cmd+scroll to zoom.");
    fitButton.onClick = [this] { fitView(); grid.repaint(); keys.repaint(); };
    addAndMakeVisible (fitButton);
    addAndMakeVisible (grid);
    addAndMakeVisible (keys);
    addAndMakeVisible (list);
    addAndMakeVisible (inspector);

    setupGlobal (attack, attackL, "Attack", 0, 5000, 200, [] (GlobalSettings& s) -> float& { return s.attackMs; }, " ms");
    setupGlobal (decay, decayL, "Decay", 0, 5000, 300, [] (GlobalSettings& s) -> float& { return s.decayMs; }, " ms");
    setupGlobal (sustain, sustainL, "Sustain", 0, 1, 0.5, [] (GlobalSettings& s) -> float& { return s.sustain; }, "");
    setupGlobal (release, releaseL, "Release", 1, 10000, 500, [] (GlobalSettings& s) -> float& { return s.releaseMs; }, " ms");
    setupGlobal (volume, volumeL, "Volume", -36, 12, -6, [] (GlobalSettings& s) -> float& { return s.volumeDb; }, " dB");
    setupGlobal (velSens, velSensL, "Vel. sens", 0, 1, 0.5, [] (GlobalSettings& s) -> float& { return s.velocitySens; }, "");
    rrMode.addItem ("Cycle", 1);
    rrMode.addItem ("Random", 2);
    rrMode.onChange = [this]
    {
        if (updatingGlobals) return;
        const int m = rrMode.getSelectedId() - 1;
        processor.edit ([m] (Instrument& ins) { ins.settings.rrMode = m; });
    };
    rrModeL.setText ("Round robin", dontSendNotification);
    rrModeL.setJustificationType (Justification::centred);
    rrModeL.setColour (Label::textColourId, ZMColours::dim);
    rrModeL.setFont (Font (FontOptions (12.0f)));
    addAndMakeVisible (rrMode);
    addAndMakeVisible (rrModeL);

    status.setColour (Label::textColourId, ZMColours::dim);
    status.setFont (Font (FontOptions (12.5f)));
    addAndMakeVisible (status);
    titleLabel.setColour (Label::textColourId, ZMColours::text);
    titleLabel.setFont (Font (FontOptions (14.0f, Font::bold)));
    titleLabel.setJustificationType (Justification::centredRight);
    addAndMakeVisible (titleLabel);

    processor.addChangeListener (this);
    setResizable (true, true);
    setResizeLimits (1000, 640, 2400, 1600);
    setSize (1260, 800);
    setWantsKeyboardFocus (true);
    refreshAll();
    setStatus ("Drag samples or a folder onto the map to start. Double-click a zone to hear it.");
    startTimerHz (30);
}

ZoneMapperEditor::~ZoneMapperEditor()
{
    processor.removeChangeListener (this);
    setLookAndFeel (nullptr);
}

void ZoneMapperEditor::setupGlobal (Slider& s, Label& l, const String& name, double lo, double hi, double skewCentre,
                                    std::function<float& (GlobalSettings&)> field, const String& suffix)
{
    s.setSliderStyle (Slider::RotaryHorizontalVerticalDrag);
    s.setTextBoxStyle (Slider::TextBoxBelow, false, 74, 18);
    s.setRange (lo, hi, hi - lo > 100 ? 1.0 : 0.01);
    if (skewCentre > lo && skewCentre < hi) s.setSkewFactorFromMidPoint (skewCentre);
    s.setTextValueSuffix (suffix);
    s.setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
    s.onDragStart = [this] { processor.pushUndoPoint(); };
    s.onValueChange = [this, &s, field]
    {
        if (updatingGlobals) return;
        const float v = (float) s.getValue();
        processor.edit ([&] (Instrument& ins) { field (ins.settings) = v; }, ! s.isMouseButtonDown());
    };
    l.setText (name, dontSendNotification);
    l.setJustificationType (Justification::centred);
    l.setColour (Label::textColourId, ZMColours::dim);
    l.setFont (Font (FontOptions (12.0f)));
    addAndMakeVisible (s);
    addAndMakeVisible (l);
}

void ZoneMapperEditor::changeListenerCallback (ChangeBroadcaster*) { refreshAll(); }

void ZoneMapperEditor::fitView()
{
    const auto& zones = processor.getInstrument().zones;
    if (zones.empty()) return;
    int lo = 127, hi = 0;
    for (auto& z : zones) { lo = jmin (lo, z.loKey); hi = jmax (hi, z.hiKey); }
    const float span = jlimit (24.0f, 128.0f, (float) (hi - lo + 1) + 6.0f);
    const float centre = (lo + hi + 1) * 0.5f;
    view.viewLo = jlimit (0.0f, 128.0f - span, centre - span * 0.5f);
    view.viewHi = view.viewLo + span;
}

void ZoneMapperEditor::refreshAll()
{
    const auto count = processor.getInstrument().zones.size();
    if ((lastZoneCount == 0 && count > 0) || processor.getProjectFile() != lastProjectFile)
        fitView();
    lastZoneCount = count;
    lastProjectFile = processor.getProjectFile();

    // drop selections of zones that no longer exist
    StringArray keep;
    for (auto& id : view.selected)
        if (processor.getInstrument().indexOf (id) >= 0) keep.add (id);
    view.selected = keep;

    list.refresh();
    inspector.refresh();
    grid.repaint();
    keys.repaint();

    const ScopedValueSetter<bool> s (updatingGlobals, true);
    const auto& st = processor.getInstrument().settings;
    attack.setValue (st.attackMs, dontSendNotification);
    decay.setValue (st.decayMs, dontSendNotification);
    sustain.setValue (st.sustain, dontSendNotification);
    release.setValue (st.releaseMs, dontSendNotification);
    volume.setValue (st.volumeDb, dontSendNotification);
    velSens.setValue (st.velocitySens, dontSendNotification);
    rrMode.setSelectedId (st.rrMode + 1, dontSendNotification);
    undoButton.setEnabled (processor.canUndo());
    redoButton.setEnabled (processor.canRedo());

    const auto f = processor.getProjectFile();
    titleLabel.setText ((f == File() ? String ("Untitled") : f.getFileNameWithoutExtension())
                        + "   |   " + String (processor.getInstrument().zones.size()) + " zones", dontSendNotification);
}

void ZoneMapperEditor::selectionChanged()
{
    list.refresh();
    inspector.refresh();
    grid.repaint();
    keys.repaint();
}

void ZoneMapperEditor::setStatus (const String& s) { status.setText (s, dontSendNotification); }

void ZoneMapperEditor::timerCallback() { grid.tick(); }

std::vector<Zone*> ZoneMapperEditor::selectedZones (Instrument& ins) const
{
    std::vector<Zone*> out;
    for (auto& z : ins.zones)
        if (view.isSelected (z.id)) out.push_back (&z);
    return out;
}

void ZoneMapperEditor::audition (const Zone& z)
{
    const int note = z.root >= z.loKey && z.root <= z.hiKey ? z.root : z.loKey;
    const float vel = jlimit (1, 127, (z.loVel + z.hiVel) / 2) / 127.0f;
    processor.keyboardState.noteOn (1, note, vel);
    Timer::callAfterDelay (600, [this, note] { processor.keyboardState.noteOff (1, note, 0.0f); });
}

void ZoneMapperEditor::deleteSelected()
{
    if (view.selected.isEmpty()) return;
    const auto sel = view.selected;
    const int n = sel.size();
    processor.edit ([&] (Instrument& ins)
    {
        ins.zones.erase (std::remove_if (ins.zones.begin(), ins.zones.end(),
                                         [&] (const Zone& z) { return sel.contains (z.id); }), ins.zones.end());
    });
    view.selected.clear();
    selectionChanged();
    setStatus ("Removed " + String (n) + (n == 1 ? " zone" : " zones") + "  (Cmd+Z to undo)");
}

void ZoneMapperEditor::addZones (std::vector<Zone> zones, const String& description)
{
    if (zones.empty()) return;
    view.selected.clear();
    for (auto& z : zones) view.selected.add (z.id);
    processor.edit ([&] (Instrument& ins) { for (auto& z : zones) ins.zones.push_back (z); });
    // make sure the new zones are visible
    int lo = 127, hi = 0;
    for (auto& z : zones) { lo = jmin (lo, z.loKey); hi = jmax (hi, z.hiKey); }
    if (lo < view.viewLo || hi + 1 > view.viewHi)
    {
        const float span = jmax (view.viewHi - view.viewLo, (float) (hi - lo + 6));
        view.viewLo = jlimit (0.0f, 128.0f - span, (float) lo - 3.0f);
        view.viewHi = view.viewLo + span;
    }
    selectionChanged();
    setStatus (description);
}

void ZoneMapperEditor::showDropMenu (const Array<File>& files, int key, const String& onZoneId)
{
    const int n = files.size();
    const auto k = noteName (key);
    PopupMenu m;
    m.addSectionHeader (String (n) + (n == 1 ? " sample" : " samples"));
    if (n == 1) m.addItem (1, "Put on " + k);
    else        m.addItem (1, "Map across keys, one per key, starting at " + k);
    m.addItem (2, "Map by note names in the file names (C3, F#2...)");
    m.addItem (3, "Map by detected pitch");
    if (n > 1)
    {
        m.addSeparator();
        m.addItem (4, "Stack on " + k + " as round robins");
        m.addItem (5, "Stack on " + k + " as velocity layers (softest first)");
    }
    const Zone* target = nullptr;
    if (onZoneId.isNotEmpty())
        target = const_cast<Instrument&> (processor.getInstrument()).find (onZoneId);
    if (target != nullptr)
    {
        m.addSeparator();
        m.addItem (6, "Add as round robins of \"" + target->name + "\" (" + rangeText (target->loKey, target->hiKey, true) + ")");
        m.addItem (7, "Add as velocity layers in \"" + target->name + "\"'s key range");
    }

    const Zone targetCopy = target != nullptr ? *target : Zone();
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (&grid).withMousePosition(),
                     [this, files, key, targetCopy, n] (int choice)
    {
        auto& fm = processor.getFormatManager();
        const auto k = noteName (key);
        switch (choice)
        {
            case 1: addZones (AutoMap::acrossKeys (files, key), "Mapped " + String (n) + " samples from " + k); break;
            case 2: addZones (AutoMap::byFileName (files, fm, key), "Mapped " + String (n) + " samples by their file names"); break;
            case 3: addZones (AutoMap::byPitch (files, fm, key), "Mapped " + String (n) + " samples by detected pitch"); break;
            case 4: addZones (AutoMap::asRoundRobins (files, key, key, key), "Stacked " + String (n) + " round robins on " + k); break;
            case 5: addZones (AutoMap::asVelocityLayers (files, key, key, key), "Stacked " + String (n) + " velocity layers on " + k); break;
            case 6:
            {
                int maxRR = 0;
                for (auto& z : processor.getInstrument().zones)
                    if (z.loKey == targetCopy.loKey && z.hiKey == targetCopy.hiKey && z.loVel == targetCopy.loVel && z.hiVel == targetCopy.hiVel)
                        maxRR = jmax (maxRR, z.rr);
                auto zones = AutoMap::asRoundRobins (files, targetCopy.loKey, targetCopy.hiKey, targetCopy.root);
                for (auto& z : zones) { z.rr += maxRR; z.loVel = targetCopy.loVel; z.hiVel = targetCopy.hiVel; }
                addZones (zones, "Added " + String (n) + " round robins to " + targetCopy.name);
                break;
            }
            case 7:
                addZones (AutoMap::asVelocityLayers (files, targetCopy.loKey, targetCopy.hiKey, targetCopy.root),
                          "Added " + String (n) + " velocity layers. Adjust the original zone's velocity range so they don't overlap.");
                break;
            default: break;
        }
    });
}

void ZoneMapperEditor::showToolsMenu()
{
    const bool sel = ! view.selected.isEmpty();
    PopupMenu m;
    m.addSectionHeader (sel ? "Selected zones (" + String (view.selected.size()) + ")" : "Select zones first");
    m.addItem (1, "Root key from file names", sel);
    m.addItem (2, "Root key from detected pitch", sel);
    m.addItem (3, "Fill key gaps between roots", sel);
    m.addItem (4, "Spread across keys (one per key)", sel);
    m.addSeparator();
    m.addItem (5, "Split velocity evenly (list order, softest first)", sel);
    m.addItem (6, "Make round robins (share the first zone's range)", sel);
    m.addItem (7, "Full velocity range (1-127)", sel);
    m.addSeparator();
    m.addItem (8, "Select all");
    m.addItem (9, "Delete selected", sel);

    m.showMenuAsync (PopupMenu::Options().withTargetComponent (&toolsButton), [this] (int choice)
    {
        auto& fm = processor.getFormatManager();
        int missed = 0;
        switch (choice)
        {
            case 1: case 2:
                processor.edit ([&] (Instrument& ins)
                {
                    for (auto* z : selectedZones (ins))
                    {
                        const int n = choice == 1 ? noteFromFileName (z->name) : AutoMap::detectPitch (File (z->path), fm);
                        if (n < 0) { ++missed; continue; }
                        const int shift = n - z->root;
                        z->root = n;
                        if (z->loKey == z->hiKey) z->loKey = z->hiKey = n;
                        else { z->loKey = jlimit (0, 127, z->loKey + shift); z->hiKey = jlimit (z->loKey, 127, z->hiKey + shift); }
                    }
                });
                setStatus (missed == 0 ? "Root keys updated" : "Root keys updated (" + String (missed) + " couldn't be worked out)");
                break;
            case 3: processor.edit ([&] (Instrument& ins) { auto z = selectedZones (ins); AutoMap::fillKeyGaps (z); }); setStatus ("Filled key gaps"); break;
            case 4:
                processor.edit ([&] (Instrument& ins)
                {
                    auto zs = selectedZones (ins);
                    int k = zs.empty() ? 60 : zs.front()->loKey;
                    for (auto* z : zs) { z->root = z->loKey = z->hiKey = jmin (127, k++); z->rr = 1; z->loVel = 1; z->hiVel = 127; }
                });
                setStatus ("Spread across keys");
                break;
            case 5: processor.edit ([&] (Instrument& ins) { auto z = selectedZones (ins); AutoMap::splitVelocity (z); }); setStatus ("Velocity split evenly"); break;
            case 6: processor.edit ([&] (Instrument& ins) { auto z = selectedZones (ins); AutoMap::makeRoundRobins (z); }); setStatus ("Made round robins"); break;
            case 7: processor.edit ([&] (Instrument& ins) { for (auto* z : selectedZones (ins)) { z->loVel = 1; z->hiVel = 127; } }); break;
            case 8:
                view.selected.clear();
                for (auto& z : processor.getInstrument().zones) view.selected.add (z.id);
                selectionChanged();
                break;
            case 9: deleteSelected(); break;
            default: break;
        }
    });
}

void ZoneMapperEditor::showExportMenu()
{
    PopupMenu m;
    m.addItem (1, "SFZ (.sfz + samples folder)...");
    m.addItem (2, "Decent Sampler (.dspreset + samples folder)...");
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (&exportButton), [this] (int choice)
    {
        if (choice == 0) return;
        const bool sfz = choice == 1;
        const auto base = processor.getProjectFile() != File() ? processor.getProjectFile().getParentDirectory()
                                                               : File::getSpecialLocation (File::userDocumentsDirectory);
        const auto nm = processor.getProjectFile() != File() ? processor.getProjectFile().getFileNameWithoutExtension() : String ("My Instrument");
        chooser = std::make_unique<FileChooser> (sfz ? "Export SFZ" : "Export Decent Sampler preset",
                                                 base.getChildFile (nm + (sfz ? ".sfz" : ".dspreset")),
                                                 sfz ? "*.sfz" : "*.dspreset");
        chooser->launchAsync (FileBrowserComponent::saveMode | FileBrowserComponent::warnAboutOverwriting,
                              [this, sfz] (const FileChooser& fc)
        {
            auto f = fc.getResult();
            if (f == File()) return;
            f = f.withFileExtension (sfz ? "sfz" : "dspreset");
            const auto err = sfz ? processor.getInstrument().exportSfz (f, processor.getFormatManager())
                                 : processor.getInstrument().exportDecentSampler (f, processor.getFormatManager());
            setStatus (err.isEmpty() ? "Exported " + f.getFileName() + " (samples copied into \"" + f.getFileNameWithoutExtension() + " Samples\")"
                                     : "Export problem: " + err);
        });
    });
}

void ZoneMapperEditor::openProject()
{
    chooser = std::make_unique<FileChooser> ("Open instrument", File::getSpecialLocation (File::userDocumentsDirectory), "*.keyrobin");
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [this] (const FileChooser& fc)
    {
        const auto f = fc.getResult();
        if (f == File()) return;
        const auto err = processor.loadProject (f);
        view.selected.clear();
        setStatus (err.isEmpty() ? "Opened " + f.getFileName() : err);
    });
}

void ZoneMapperEditor::saveProject (bool saveAs)
{
    const auto current = processor.getProjectFile();
    if (! saveAs && current != File())
    {
        const auto err = processor.saveProject (current);
        setStatus (err.isEmpty() ? "Saved " + current.getFileName() : err);
        return;
    }
    chooser = std::make_unique<FileChooser> ("Save instrument",
                                             File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("My Instrument.keyrobin"),
                                             "*.keyrobin");
    chooser->launchAsync (FileBrowserComponent::saveMode | FileBrowserComponent::warnAboutOverwriting, [this] (const FileChooser& fc)
    {
        auto f = fc.getResult();
        if (f == File()) return;
        f = f.withFileExtension ("keyrobin");
        const auto err = processor.saveProject (f);
        setStatus (err.isEmpty() ? "Saved " + f.getFileName() + " (it points to your sample files, so keep them where they are)" : err);
    });
}

void ZoneMapperEditor::addSamples()
{
    chooser = std::make_unique<FileChooser> ("Add samples", File::getSpecialLocation (File::userMusicDirectory),
                                             processor.getFormatManager().getWildcardForAllFormats());
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles
                              | FileBrowserComponent::canSelectMultipleItems | FileBrowserComponent::canSelectDirectories,
                          [this] (const FileChooser& fc)
    {
        Array<File> files;
        for (auto& f : fc.getResults()) collectAudioFiles (f, processor, files);
        AutoMap::sortNaturally (files);
        if (files.isEmpty()) return;
        // start after the highest mapped key, or at C3
        int key = 60;
        for (auto& z : processor.getInstrument().zones) key = jmax (key, z.hiKey + 1);
        showDropMenu (files, jmin (127, key), {});
    });
}

bool ZoneMapperEditor::keyPressed (const KeyPress& k)
{
    const auto mods = k.getModifiers();
    if (k == KeyPress ('z', ModifierKeys::commandModifier, 0)) { processor.undo(); return true; }
    if (k == KeyPress ('z', ModifierKeys::commandModifier | ModifierKeys::shiftModifier, 0)
        || k == KeyPress ('y', ModifierKeys::commandModifier, 0)) { processor.redo(); return true; }
    if (k == KeyPress ('s', ModifierKeys::commandModifier, 0)) { saveProject (false); return true; }
    if (k == KeyPress ('o', ModifierKeys::commandModifier, 0)) { openProject(); return true; }
    if (k == KeyPress ('a', ModifierKeys::commandModifier, 0))
    {
        view.selected.clear();
        for (auto& z : processor.getInstrument().zones) view.selected.add (z.id);
        selectionChanged();
        return true;
    }
    if (k.isKeyCode (KeyPress::deleteKey) || k.isKeyCode (KeyPress::backspaceKey)) { deleteSelected(); return true; }

    const bool left = k.isKeyCode (KeyPress::leftKey), right = k.isKeyCode (KeyPress::rightKey);
    const bool up = k.isKeyCode (KeyPress::upKey), down = k.isKeyCode (KeyPress::downKey);
    if ((left || right || up || down) && ! view.selected.isEmpty())
    {
        const int step = mods.isShiftDown() ? 12 : 1;
        const int dk = left ? -step : right ? step : 0;
        const int dv = up ? step : down ? -step : 0;
        processor.edit ([&] (Instrument& ins)
        {
            for (auto* z : selectedZones (ins))
            {
                const int kk = jlimit (-z->loKey, 127 - z->hiKey, dk);
                const int vv = jlimit (1 - z->loVel, 127 - z->hiVel, dv);
                z->loKey += kk; z->hiKey += kk; z->root = jlimit (0, 127, z->root + kk);
                z->loVel += vv; z->hiVel += vv;
            }
        });
        return true;
    }
    return false;
}

void ZoneMapperEditor::paint (Graphics& g)
{
    g.fillAll (ZMColours::bg);
    g.setColour (ZMColours::text);
    g.setFont (Font (FontOptions (18.0f, Font::bold)));
    g.drawText ("KEY", 14, 0, 44, 48, Justification::centredLeft);
    g.setColour (ZMColours::accent);
    g.drawText ("ROBIN", 52, 0, 64, 48, Justification::centredLeft);
    g.setColour (ZMColours::dim);
    g.setFont (Font (FontOptions (11.5f)));
    g.drawText ("v" + String (JucePlugin_VersionString).upToLastOccurrenceOf (".", false, false), 116, 4, 34, 48, Justification::centredLeft);

    g.setColour (ZMColours::panel);
    g.fillRect (0, getHeight() - 124, getWidth(), 124);
    g.setColour (ZMColours::line);
    g.drawHorizontalLine (getHeight() - 124, 0.0f, (float) getWidth());
    g.drawHorizontalLine (48, 0.0f, (float) getWidth());
}

void ZoneMapperEditor::resized()
{
    auto r = getLocalBounds();
    auto bar = r.removeFromTop (48).reduced (8, 9);
    bar.removeFromLeft (150);
    auto place = [&bar] (Button& b, int w) { b.setBounds (bar.removeFromLeft (w)); bar.removeFromLeft (6); };
    place (newButton, 54); place (openButton, 70); place (saveButton, 56); place (saveAsButton, 84);
    bar.removeFromLeft (10);
    place (addButton, 120);
    bar.removeFromLeft (10);
    place (toolsButton, 70); place (exportButton, 70);
    bar.removeFromLeft (10);
    place (undoButton, 56); place (redoButton, 56);
    titleLabel.setBounds (bar);

    auto bottom = r.removeFromBottom (124).reduced (12, 6);
    status.setBounds (bottom.removeFromBottom (20));
    auto knobs = bottom;
    for (auto pr : { std::make_pair (&attack, &attackL), std::make_pair (&decay, &decayL), std::make_pair (&sustain, &sustainL),
                      std::make_pair (&release, &releaseL), std::make_pair (&volume, &volumeL), std::make_pair (&velSens, &velSensL) })
    {
        auto col = knobs.removeFromLeft (90);
        pr.second->setBounds (col.removeFromTop (16));
        pr.first->setBounds (col);
    }
    knobs.removeFromLeft (12);
    auto rr = knobs.removeFromLeft (130);
    rrModeL.setBounds (rr.removeFromTop (16));
    rrMode.setBounds (rr.removeFromTop (30).reduced (6, 2));
    knobs.removeFromLeft (16);
    fitButton.setBounds (knobs.removeFromLeft (110).withSizeKeepingCentre (110, 30).translated (0, -6));

    list.setBounds (r.removeFromLeft (290).reduced (8, 8).withTrimmedRight (0));
    inspector.setBounds (r.removeFromRight (296).reduced (0, 8).withTrimmedRight (8));
    auto centre = r.reduced (8, 8);
    keys.setBounds (centre.removeFromBottom (64));
    centre.removeFromBottom (4);
    grid.setBounds (centre);
}
