import QtQuick

/**
 * Chooses which editors the main window shows and how it divides its width in
 * split mode, where the map and the object editor are visible together.
 *
 * Both editors bind the same keys (Undo, Save, Find), so exactly one of them
 * owns the keyboard at a time: the one that was used last.
 */
QtObject {
    id: split
    required property var settings
    property real windowWidth: 0
    /** Width the user chose for a docked palette; 0 when it is collapsed or floating. */
    property real paletteWidth: 0
    /** Narrowest width a docked palette can be squeezed to. */
    property real minimumPaletteWidth: 160
    /** "map", "split" or "objects". */
    property string mode: "map"
    /** In split mode, true while the object editor is the half in use. */
    property bool objectsActive: false

    readonly property int minimumMapWidth: 240
    readonly property int minimumObjectsWidth: 628
    readonly property int handleWidth: 6
    readonly property int windowMargins: 20
    readonly property real automaticShare: 0.41

    readonly property bool available: windowWidth >= minimumObjectsWidth + handleWidth + minimumMapWidth + windowMargins + (paletteWidth > 0 ? minimumPaletteWidth : 0)
    /** False in split mode while the window is too narrow; the map is shown alone until it fits again. */
    readonly property bool splitShown: mode === "split" && available
    readonly property bool objectsOnly: mode === "objects"
    readonly property bool objectsShown: objectsOnly || splitShown
    readonly property bool objectsOwnKeyboard: objectsOnly || (splitShown && objectsActive)

    readonly property real maximumObjectsWidth: Math.max(minimumObjectsWidth, windowWidth - paletteWidth - minimumMapWidth - handleWidth - windowMargins)
    /** Width of the object editor in split mode; a saved width of 0 follows the window. */
    readonly property real objectsWidth: clampWidth(settings.splitObjectsWidth > 0 ? settings.splitObjectsWidth : windowWidth * automaticShare)
    /** Space the map side gives up at the right window edge. */
    readonly property real extent: splitShown ? objectsWidth + handleWidth : 0
    /** Widest docked palette that still leaves the map its minimum width. */
    readonly property real maximumPaletteWidth: splitShown ? Math.max(minimumPaletteWidth, windowWidth - extent - minimumMapWidth - windowMargins) : Infinity

    function clampWidth(value) {
        return Math.round(Math.max(minimumObjectsWidth, Math.min(value, maximumObjectsWidth)));
    }
    function resizeObjects(width) {
        settings.splitObjectsWidth = clampWidth(width);
    }
    function resetWidth() {
        settings.splitObjectsWidth = 0;
    }
}
