import QtQuick

ListModel {
    id: filter
    property var sourceModel
    property var sprReader: null
    property var brushStore
    property bool hideInvisibleSprites: false
    property bool useDoodadPreviews: true
    property bool hideNamedItems: false
    property string searchText: ""
    property string mode: "all"
    property var ids: []

    function rebuild() {
        clear();
        if (!sourceModel || typeof sourceModel.get !== "function")
            return;
        for (let i = 0; i < sourceModel.count; ++i) {
            const item = sourceModel.get(i);
            if (hideInvisibleSprites && !itemHasVisibleSprite(item.serverId))
                continue;
            if (hideNamedItems && item.itemName.trim().length > 0)
                continue;
            if (mode === "ids" && ids.indexOf(item.serverId) < 0)
                continue;
            if (searchText !== "" && String(item.serverId).indexOf(searchText) < 0
                    && item.itemName.indexOf(searchText) < 0)
                continue;
            append({serverId: item.serverId, clientId:item.clientId || 0,
                    itemGroup:item.itemGroup || 0, itemName: item.itemName, spriteIds:item.spriteIds || [],
                    itemWidth:item.itemWidth || 1,itemHeight:item.itemHeight || 1,layers:item.layers || 1});
        }
    }
    function setIds(values) {
        ids = values;
        mode = "ids";
        rebuild();
    }
    function setOrderedIds(values) { setIds(values.map(entry => typeof entry === "object" ? entry.id : entry)); }
    function serverIdAtRow(row) { return get(row).serverId; }
    function rowForServerId(id) {
        for (let i = 0; i < count; ++i)
            if (get(i).serverId === id) return i;
        return -1;
    }
    function itemHasVisibleSprite(id) {
        return !sprReader || typeof sprReader.itemHasVisibleSprite !== "function"
                || sprReader.itemHasVisibleSprite(sourceModel.clientIdForServerId(id));
    }
    function doodadHasVisibleSprite(name) { return true; }
    onSourceModelChanged: rebuild()
    onModeChanged: rebuild()
    onSearchTextChanged: rebuild()
    onHideNamedItemsChanged: rebuild()
    onHideInvisibleSpritesChanged: rebuild()
    onSprReaderChanged: rebuild()
    property Connections spriteConnections: Connections {
        target: filter.sprReader
        ignoreUnknownSignals: true
        function onItemImagesChanged() { filter.rebuild(); }
    }
}
