#pragma once

#include <QMouseEvent>

static bool testSelectionReplace(OtbReader &otb, DatReader &dat, SprReader &spr)
{
    OtbmReader map;
    if (!map.newMap(1024, 1024, 860, 2, 22)) return false;

    for (int x = 100; x <= 102; ++x) {
        if (!map.placeItem(x, 100, 7, 1000, 0, false, true)
            || !map.placeItem(x, 100, 7, 1001, 1, false, false)
            || !map.placeItem(x, 100, 7, 1002, 2, false, false))
            return false;
    }
    if (!map.addContainerChild(100, 100, 7, {2}, 1001)) return false;
    if (!map.placeItem(100, 100, 8, 1000, 0, false, true)) return false;

    class ReplaceSelectionView : public MapView {
    public:
        using MapView::mousePressEvent;
        using MapView::mouseReleaseEvent;
    } view;
    view.setOtb(&otb);
    view.setDat(&dat);
    view.setSpr(&spr);
    view.setOtbm(&map);
    view.setSize({320, 320});
    view.setTileSize(32);
    view.centerOnPosition(100, 100, 7);
    view.setSelectionMode(true);

    const auto pointer = [&](QEvent::Type type, int x, Qt::KeyboardModifiers modifiers) {
        const QPointF point((x + 0.5 - view.renderOriginX()) * view.tileSize(),
                            (100.5 - view.renderOriginY()) * view.tileSize());
        QMouseEvent event(type, point, point, Qt::LeftButton,
            type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, modifiers);
        if (type == QEvent::MouseButtonPress) view.mousePressEvent(&event);
        else view.mouseReleaseEvent(&event);
    };

    // Select tiles (100,100,7) and (101,100,7); leave (102,100,7) and (100,100,8) outside.
    pointer(QEvent::MouseButtonPress, 100, Qt::ShiftModifier);
    pointer(QEvent::MouseButtonRelease, 101, Qt::ShiftModifier);
    if (!require(view.selectionCount() == 2, "Selection replace fixture did not select 2 tiles")) return false;

    const QVariantList summary = view.selectionItemSummary();
    if (!require(summary.size() == 3, "selectionItemSummary should list 3 unique IDs")) return false;
    if (!require(summary[0].toMap().value(QStringLiteral("serverId")).toInt() == 1000
                     && summary[0].toMap().value(QStringLiteral("count")).toInt() == 2
                     && summary[1].toMap().value(QStringLiteral("serverId")).toInt() == 1001
                     && summary[1].toMap().value(QStringLiteral("count")).toInt() == 3
                     && summary[2].toMap().value(QStringLiteral("serverId")).toInt() == 1002
                     && summary[2].toMap().value(QStringLiteral("count")).toInt() == 2,
                 "selectionItemSummary counts (including nested container items) did not match"))
        return false;

    // Simultaneous swap 1000 <-> 1001 while leaving 1002 untouched.
    const QVariantList rules = {
        QVariantMap{{QStringLiteral("fromId"), 1000}, {QStringLiteral("toId"), 1001}},
        QVariantMap{{QStringLiteral("fromId"), 1001}, {QStringLiteral("toId"), 1000}},
        QVariantMap{{QStringLiteral("fromId"), 1002}, {QStringLiteral("toId"), 1002}},
    };
    const int replaced = view.replaceItemsBatchOnSelection(rules);
    if (!require(replaced == 5, "Batch replace should report 5 replaced items (2x 1000 + 3x 1001)")) return false;

    const auto checkSwapped = [&]() -> bool {
        const auto *t0 = map.tileAt(100, 100, 7);
        const auto *t1 = map.tileAt(101, 100, 7);
        const auto *outside = map.tileAt(102, 100, 7);
        const auto *lower = map.tileAt(100, 100, 8);
        if (!t0 || !t1 || !outside || !lower) return false;
        if (t0->items.size() != 3 || t1->items.size() != 3 || outside->items.size() != 3 || lower->items.size() != 1)
            return false;
        if (t0->items[0].server_id != 1001 || t0->items[1].server_id != 1000 || t0->items[2].server_id != 1002)
            return false;
        if (t0->items[2].childItems().size() != 1 || t0->items[2].childItems()[0].server_id != 1000)
            return false;
        if (t1->items[0].server_id != 1001 || t1->items[1].server_id != 1000 || t1->items[2].server_id != 1002)
            return false;
        // Outside selection must be untouched.
        if (outside->items[0].server_id != 1000 || outside->items[1].server_id != 1001
            || outside->items[2].server_id != 1002)
            return false;
        if (lower->items[0].server_id != 1000) return false;
        return true;
    };

    const auto checkOriginal = [&]() -> bool {
        const auto *t0 = map.tileAt(100, 100, 7);
        const auto *t1 = map.tileAt(101, 100, 7);
        if (!t0 || !t1 || t0->items.size() != 3 || t1->items.size() != 3) return false;
        if (t0->items[0].server_id != 1000 || t0->items[1].server_id != 1001 || t0->items[2].server_id != 1002)
            return false;
        if (t0->items[2].childItems().size() != 1 || t0->items[2].childItems()[0].server_id != 1001)
            return false;
        return t1->items[0].server_id == 1000 && t1->items[1].server_id == 1001 && t1->items[2].server_id == 1002;
    };

    if (!require(checkSwapped(), "Batch replace did not swap selected IDs cleanly without affecting outside tiles"))
        return false;

    // Single undo must restore the entire batch.
    view.undo();
    if (!require(checkOriginal(), "Single undo did not restore all batch-replaced items")) return false;

    // Single redo must reapply the entire batch.
    view.redo();
    if (!require(checkSwapped(), "Single redo did not reapply all batch-replaced items")) return false;

    // The same rules on the entire map swap every tile, in one undo step.
    view.undo();
    if (!require(view.replaceItemsBatchOnMap(rules) == 8, "Map replace should swap 4x 1000 and 4x 1001")) return false;
    const auto idsAt = [&](int x, int z) {
        QList<int> ids;
        for (const OtbmMapItem &item : map.tileAt(x, 100, z)->items) ids.append(item.server_id);
        return ids;
    };
    if (!require(idsAt(100, 7) == QList<int>({1001, 1000, 1002}) && idsAt(102, 7) == QList<int>({1001, 1000, 1002})
                && idsAt(100, 8) == QList<int>({1001}) && map.tileAt(100, 100, 7)->items[2].childItems()[0].server_id == 1000,
            "Map replace did not swap the items on every floor"))
        return false;
    view.undo();
    return require(checkOriginal() && idsAt(100, 8) == QList<int>({1000}), "One undo did not restore the whole map");
}
