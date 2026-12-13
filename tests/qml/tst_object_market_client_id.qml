import QtQuick
import QtTest
import Tibia 1.0
import "../../editor/qml/objects" as Objects

Item {
    width: 960
    height: 760

    Objects.ItemInspector {
        id: inspector
        anchors.fill: parent
    }

    TestCase {
        name: "ObjectMarketClientIdButton"
        when: windowShown

        function resetEditor(overrides) {
            Backend.objectEditor.loaded = true;
            Backend.objectEditor.category = 0;
            Backend.objectEditor.selected = 0;
            Backend.objectEditor.serverId = -1;
            Backend.objectEditor.info = {folder: "test-" + Math.random(), version: 10.98, spriteDimension: "32x32", otb: false, durations: false};
            Backend.objectEditor.details = Object.assign({
                itemId: 3274,
                title: "Magic Sword",
                itemWidth: 1,
                itemHeight: 1,
                layers: 1,
                frames: 1,
                patternX: 1,
                patternY: 1,
                patternZ: 1,
                spriteIds: [1],
                hasMarket: true,
                marketName: "magic sword",
                marketCategory: 20,
                marketTradeAs: 0,
                marketShowAs: 0,
                marketVocation: 0,
                marketLevel: 80
            }, overrides || {});
            Backend.objectEditor.savedValuesCalls = [];
            Backend.objectEditor.changed();
            wait(20);
        }

        function test_button_is_right_of_trade_as_and_show_as() {
            resetEditor({hasMarket: true, itemId: 3274});
            const tradeAs = findChild(inspector, "marketTradeAsField");
            const showAs = findChild(inspector, "marketShowAsField");
            const button = findChild(inspector, "marketUseClientIdButton");
            verify(tradeAs !== null);
            verify(showAs !== null);
            verify(button !== null);
            verify(button.visible);
            verify(button.enabled);

            const tradeRect = tradeAs.mapToItem(inspector, 0, 0, tradeAs.width, tradeAs.height);
            const showRect = showAs.mapToItem(inspector, 0, 0, showAs.width, showAs.height);
            const buttonRect = button.mapToItem(inspector, 0, 0, button.width, button.height);

            verify(buttonRect.x >= tradeRect.x + tradeRect.width);
            verify(buttonRect.x >= showRect.x + showRect.width);
            verify(buttonRect.y >= tradeRect.y - 2);
            verify(buttonRect.y + buttonRect.height <= showRect.y + showRect.height + 2);
        }

        function test_clicking_button_fills_trade_as_and_show_as_with_client_id() {
            resetEditor({hasMarket: true, itemId: 3274, marketTradeAs: 100, marketShowAs: 200});
            const button = findChild(inspector, "marketUseClientIdButton");
            verify(button !== null);
            verify(button.enabled);

            button.clicked();
            compare(inspector.draft.marketTradeAs, 3274);
            compare(inspector.draft.marketShowAs, 3274);
            verify(inspector.clientChangesPending);

            inspector.saveDraft();
            compare(Backend.objectEditor.savedValuesCalls.length, 1);
            compare(Backend.objectEditor.savedValuesCalls[0].marketTradeAs, 3274);
            compare(Backend.objectEditor.savedValuesCalls[0].marketShowAs, 3274);
            compare(Backend.objectEditor.details.marketTradeAs, 3274);
            compare(Backend.objectEditor.details.marketShowAs, 3274);
        }

        function test_button_disabled_when_not_on_market_or_invalid_client_id() {
            resetEditor({hasMarket: false, itemId: 3274});
            const button = findChild(inspector, "marketUseClientIdButton");
            verify(button !== null);
            verify(!button.enabled);

            resetEditor({hasMarket: true, itemId: 70000});
            verify(!button.enabled);

            resetEditor({hasMarket: true, itemId: 0});
            verify(!button.enabled);
        }
    }
}
