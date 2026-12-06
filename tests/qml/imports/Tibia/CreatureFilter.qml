import QtQuick

ListModel {
    property var sourceModel
    property string searchText: ""
    property string typeFilter: "all"
    property list<string> collectionMonsters: []
    onSourceModelChanged: refresh()
    onSearchTextChanged: refresh()
    onTypeFilterChanged: refresh()
    onCollectionMonstersChanged: refresh()

    function refresh() {
        clear();
        for (const creature of sourceModel || []) {
            if (typeFilter === "npc" && !creature.isNpc
                    || typeFilter === "monster" && creature.isNpc
                    || typeFilter === "collection" && (creature.isNpc || !collectionMonsters.includes(creature.name)))
                continue;
            if (creature.name.toLowerCase().includes(searchText.toLowerCase()))
                append(creature);
        }
    }

    function rowForCreature(name, isNpc) {
        for (let row = 0; row < count; ++row) {
            const creature = get(row);
            if (creature.name === name && creature.isNpc === isNpc)
                return row;
        }
        return -1;
    }
}
